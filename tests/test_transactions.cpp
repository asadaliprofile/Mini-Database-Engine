#include "db/Database.h"
#include "engine/QueryExecutor.h"
#include "engine/TransactionManager.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

using namespace std;

engine::QueryResult runSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());

    return executor.execute(parser.parse());
}

bool rejects(
    const function<void()>& operation
) {
    try {
        operation();
        return false;
    }
    catch (const exception&) {
        return true;
    }
}

int main() {
    int passed = 0;
    int failed = 0;

    auto test = [&](
        const string& name,
        const function<bool()>& check
    ) {
        try {
            const bool success = check();

            cout << (success ? "[PASS] " : "[FAIL] ")
                 << name << '\n';

            if (success) ++passed;
            else ++failed;
        }
        catch (const exception& error) {
            cout << "[FAIL] " << name
                 << " -- " << error.what() << '\n';
            ++failed;
        }
    };

    db::Database database;
    engine::QueryExecutor executor(database);
    engine::TransactionManager transactions(database);

    runSQL(
        executor,
        "CREATE TABLE accounts ("
        "id INTEGER PRIMARY KEY, "
        "owner TEXT NOT NULL, "
        "balance INTEGER);"
    );

    runSQL(
        executor,
        "INSERT INTO accounts VALUES "
        "(1, 'Asad', 1000);"
    );

    runSQL(
        executor,
        "INSERT INTO accounts VALUES "
        "(2, 'Ali', 2000);"
    );

    auto& accounts = database.getTable("accounts");
    accounts.createIndex("balance");

    auto balanceOf = [&](int64_t id) -> int64_t {
        const auto result = runSQL(
            executor,
            "SELECT balance FROM accounts WHERE id = " +
            to_string(id) + ";"
        );

        if (result.rows.size() != 1) {
            throw runtime_error("Account not found.");
        }

        return get<int64_t>(result.rows[0][0]);
    };

    // Transaction state.
    test("Initially no active transaction", [&] {
        return !transactions.isActive();
    });

    test("COMMIT without BEGIN is rejected", [&] {
        return rejects([&] {
            transactions.commit();
        });
    });

    test("ROLLBACK without BEGIN is rejected", [&] {
        return rejects([&] {
            transactions.rollback();
        });
    });

    transactions.begin();

    test("BEGIN activates transaction", [&] {
        return transactions.isActive();
    });

    test("Nested BEGIN is rejected", [&] {
        return rejects([&] {
            transactions.begin();
        }) && transactions.isActive();
    });

    // Modify two rows within one transaction.
    runSQL(
        executor,
        "UPDATE accounts SET balance = 500 "
        "WHERE id = 1;"
    );

    runSQL(
        executor,
        "UPDATE accounts SET balance = 2500 "
        "WHERE id = 2;"
    );

    test("Uncommitted changes are visible in session", [&] {
        return balanceOf(1) == 500 &&
               balanceOf(2) == 2500;
    });

    transactions.rollback();

    test("ROLLBACK deactivates transaction", [&] {
        return !transactions.isActive();
    });

    test("ROLLBACK restores first account", [&] {
        return balanceOf(1) == 1000;
    });

    test("ROLLBACK restores second account", [&] {
        return balanceOf(2) == 2000;
    });

    test("Primary-key index survives ROLLBACK", [&] {
        const auto& table =
            database.getTable("accounts");

        const auto result =
            table.indexedLookup("id", int64_t{1});

        return table.hasIndex("id") &&
               result.has_value() &&
               *result == vector<size_t>{0};
    });

    test("Secondary index survives ROLLBACK", [&] {
        const auto& table =
            database.getTable("accounts");

        const auto result =
            table.indexedLookup(
                "balance", int64_t{2000}
            );

        return table.hasIndex("balance") &&
               result.has_value() &&
               *result == vector<size_t>{1};
    });

    // Commit a transaction.
    transactions.begin();

    runSQL(
        executor,
        "UPDATE accounts SET balance = 700 "
        "WHERE id = 1;"
    );

    runSQL(
        executor,
        "UPDATE accounts SET balance = 2300 "
        "WHERE id = 2;"
    );

    transactions.commit();

    test("COMMIT deactivates transaction", [&] {
        return !transactions.isActive();
    });

    test("COMMIT preserves first change", [&] {
        return balanceOf(1) == 700;
    });

    test("COMMIT preserves second change", [&] {
        return balanceOf(2) == 2300;
    });

    test("Indexes reflect committed changes", [&] {
        const auto& table =
            database.getTable("accounts");

        const auto matches =
            table.indexedLookup(
                "balance", int64_t{2300}
            );

        return matches.has_value() &&
               *matches == vector<size_t>{1};
    });

    // INSERT inside a transaction.
    transactions.begin();

    runSQL(
        executor,
        "INSERT INTO accounts VALUES "
        "(3, 'Sara', 3000);"
    );

    test("INSERT is visible before COMMIT", [&] {
        const auto result = runSQL(
            executor,
            "SELECT COUNT(*) FROM accounts;"
        );

        return get<int64_t>(result.rows[0][0]) == 3;
    });

    transactions.rollback();

    test("ROLLBACK removes inserted rows", [&] {
        const auto result = runSQL(
            executor,
            "SELECT COUNT(*) FROM accounts;"
        );

        return get<int64_t>(result.rows[0][0]) == 2;
    });

    // DELETE inside a transaction.
    transactions.begin();

    runSQL(
        executor,
        "DELETE FROM accounts WHERE id = 2;"
    );

    test("DELETE is visible before ROLLBACK", [&] {
        const auto result = runSQL(
            executor,
            "SELECT COUNT(*) FROM accounts;"
        );

        return get<int64_t>(result.rows[0][0]) == 1;
    });

    transactions.rollback();

    test("ROLLBACK restores deleted rows", [&] {
        return balanceOf(2) == 2300;
    });

    // Schema changes must also roll back.
    transactions.begin();

    runSQL(
        executor,
        "CREATE TABLE temporary_records "
        "(id INTEGER PRIMARY KEY);"
    );

    test("CREATE TABLE visible in transaction", [&] {
        return database.hasTable("temporary_records");
    });

    transactions.rollback();

    test("ROLLBACK removes newly created tables", [&] {
        return !database.hasTable("temporary_records");
    });

    // Constraint violations should not corrupt
    // a transaction or automatically close it.
    transactions.begin();

    test("Constraints remain active in transaction", [&] {
        return rejects([&] {
            runSQL(
                executor,
                "INSERT INTO accounts VALUES "
                "(1, 'Duplicate', 999);"
            );
        });
    });

    test("Failed statement leaves transaction active", [&] {
        return transactions.isActive() &&
               balanceOf(1) == 700;
    });

    // A valid operation can follow a failed one.
    runSQL(
        executor,
        "UPDATE accounts SET balance = 800 "
        "WHERE id = 1;"
    );

    transactions.commit();

    test("COMMIT succeeds after handled SQL error", [&] {
        return balanceOf(1) == 800;
    });

    // Verify that rollback does not modify
    // previously committed data.
    transactions.begin();

    runSQL(
        executor,
        "UPDATE accounts SET balance = 100 "
        "WHERE id = 1;"
    );

    transactions.rollback();

    test("ROLLBACK preserves earlier COMMIT", [&] {
        return balanceOf(1) == 800;
    });

    // Test an empty transaction.
    transactions.begin();
    transactions.commit();

    test("Empty transaction can be committed", [&] {
        return !transactions.isActive() &&
               balanceOf(2) == 2300;
    });

    cout << "\n===== TRANSACTION TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
