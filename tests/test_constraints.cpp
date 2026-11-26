
#include "db/Database.h"
#include "engine/QueryExecutor.h"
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

bool rejectsSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    try {
        (void)runSQL(executor, query);
        return false;
    }
    catch (const exception&) {
        return true;
    }
}

int main() {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool condition, const string& name) {
        cout << (condition ? "[PASS] " : "[FAIL] ")
             << name << '\n';

        if (condition) {
            ++passed;
        }
        else {
            ++failed;
        }
    };

    auto queryCheck = [&](
        engine::QueryExecutor& executor,
        const string& name,
        const string& query,
        const function<bool(
            const engine::QueryResult&)>& verify
    ) {
        try {
            check(verify(runSQL(executor, query)), name);
        }
        catch (const exception& error) {
            cout << "  Error: " << error.what() << '\n';
            check(false, name);
        }
    };

    db::Database database;
    engine::QueryExecutor executor(database);

    // Create a table containing all constraint types.
    const auto created = runSQL(
        executor,
        "CREATE TABLE employees ("
        "id INTEGER PRIMARY KEY, "
        "name TEXT NOT NULL, "
        "email TEXT UNIQUE, "
        "salary INTEGER);"
    );

    // Test 1: Table creation.
    check(
        database.hasTable("employees") &&
        !created.message.empty(),
        "Create constrained table"
    );

    const auto& columns =
        database.getTable("employees").columns();

    // Test 2: PRIMARY KEY metadata.
    check(
        columns[0].primaryKey,
        "PRIMARY KEY stored in schema"
    );

    // Test 3: NOT NULL metadata.
    check(
        columns[1].notNull,
        "NOT NULL stored in schema"
    );

    // Test 4: UNIQUE metadata.
    check(
        columns[2].unique,
        "UNIQUE stored in schema"
    );

    // Test 5: Valid INSERT.
    queryCheck(
        executor,
        "Insert valid constrained record",
        "INSERT INTO employees VALUES "
        "(1, 'Asad', 'asad@example.com', 5000);",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 6: Duplicate primary key.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO employees VALUES "
            "(1, 'Ali', 'ali@example.com', 4000);"
        ),
        "Reject duplicate PRIMARY KEY"
    );

    // Test 7: NULL primary key.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO employees VALUES "
            "(NULL, 'Ali', 'ali@example.com', 4000);"
        ),
        "Reject NULL PRIMARY KEY"
    );

    // Test 8: NULL in NOT NULL column.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO employees VALUES "
            "(2, NULL, 'ali@example.com', 4000);"
        ),
        "Reject NULL in NOT NULL column"
    );

    // Test 9: Duplicate UNIQUE value.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO employees VALUES "
            "(2, 'Ali', 'asad@example.com', 4000);"
        ),
        "Reject duplicate UNIQUE value"
    );

    // Test 10: Invalid inserts preserve rows.
    check(
        database.getTable("employees").rowCount() == 1,
        "Failed INSERT preserves existing data"
    );

    // Test 11: A NULL in a nullable column.
    queryCheck(
        executor,
        "Allow NULL in nullable UNIQUE column",
        "INSERT INTO employees VALUES "
        "(2, 'Ali', NULL, 4000);",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 12: Multiple NULL values are permitted
    // in a nullable UNIQUE column.
    queryCheck(
        executor,
        "Allow multiple NULLs in UNIQUE column",
        "INSERT INTO employees VALUES "
        "(3, 'Sara', NULL, 6000);",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 13: NULL remains NULL when selected.
    queryCheck(
        executor,
        "SELECT preserves NULL",
        "SELECT email FROM employees WHERE id = 2;",
        [](const auto& result) {
            return result.rows.size() == 1 &&
                holds_alternative<monostate>(
                    result.rows[0][0]
                );
        }
    );

    // Test 14: UPDATE can assign an existing
    // non-NULL unique value only if it is unused.
    check(
        rejectsSQL(
            executor,
            "UPDATE employees SET email = "
            "'asad@example.com' WHERE id = 2;"
        ),
        "Reject UPDATE violating UNIQUE"
    );

    // Test 15: PRIMARY KEY cannot be duplicated.
    check(
        rejectsSQL(
            executor,
            "UPDATE employees SET id = 1 WHERE id = 3;"
        ),
        "Reject UPDATE duplicating PRIMARY KEY"
    );

    // Test 16: NOT NULL applies during UPDATE.
    check(
        rejectsSQL(
            executor,
            "UPDATE employees SET name = NULL "
            "WHERE id = 3;"
        ),
        "Reject UPDATE violating NOT NULL"
    );

    // Test 17: PRIMARY KEY cannot become NULL.
    check(
        rejectsSQL(
            executor,
            "UPDATE employees SET id = NULL "
            "WHERE id = 2;"
        ),
        "Reject UPDATE setting PRIMARY KEY to NULL"
    );

    // Test 18: Failed updates preserve all records.
    queryCheck(
        executor,
        "Failed UPDATE preserves original data",
        "SELECT id, name, email FROM employees "
        "ORDER BY id;",
        [](const auto& result) {
            return result.rows.size() == 3 &&
                get<int64_t>(result.rows[0][0]) == 1 &&
                get<int64_t>(result.rows[1][0]) == 2 &&
                get<int64_t>(result.rows[2][0]) == 3 &&
                get<string>(result.rows[2][1]) == "Sara" &&
                holds_alternative<monostate>(
                    result.rows[1][2]
                );
        }
    );

    // Test 19: Valid UPDATE succeeds.
    queryCheck(
        executor,
        "Valid constrained UPDATE succeeds",
        "UPDATE employees SET email = "
        "'ali@example.com' WHERE id = 2;",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 20: UPDATE from a non-NULL value
    // to NULL is allowed for nullable columns.
    queryCheck(
        executor,
        "UPDATE nullable column to NULL",
        "UPDATE employees SET email = NULL "
        "WHERE id = 1;",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 21: NULL assignment persisted in memory.
    queryCheck(
        executor,
        "Updated NULL value is retrievable",
        "SELECT email FROM employees WHERE id = 1;",
        [](const auto& result) {
            return result.rows.size() == 1 &&
                holds_alternative<monostate>(
                    result.rows[0][0]
                );
        }
    );

    // Test 22: Multiple primary keys are unsupported.
    check(
        rejectsSQL(
            executor,
            "CREATE TABLE bad_keys ("
            "id INTEGER PRIMARY KEY, "
            "code INTEGER PRIMARY KEY);"
        ) &&
        !database.hasTable("bad_keys"),
        "Reject multiple primary-key columns"
    );

    // Test 23: Duplicate constraint syntax.
    check(
        rejectsSQL(
            executor,
            "CREATE TABLE bad_unique ("
            "email TEXT UNIQUE UNIQUE);"
        ),
        "Reject duplicate UNIQUE declaration"
    );

    // Test 24: Combined UNIQUE and NOT NULL.
    runSQL(
        executor,
        "CREATE TABLE accounts ("
        "id INTEGER PRIMARY KEY, "
        "username TEXT UNIQUE NOT NULL);"
    );

    check(
        rejectsSQL(
            executor,
            "INSERT INTO accounts VALUES (1, NULL);"
        ),
        "Combined UNIQUE NOT NULL rejects NULL"
    );

    // Test 25: UNIQUE also protects direct C++ calls.
    {
        bool rejected = false;

        try {
            database.getTable("employees").insert({
                int64_t{4},
                string{"John"},
                string{"ali@example.com"},
                int64_t{3500}
            });
        }
        catch (const invalid_argument&) {
            rejected = true;
        }

        check(
            rejected &&
            database.getTable("employees").rowCount() == 3,
            "Direct table insertion enforces UNIQUE"
        );
    }

    // Test 26: Replacement rows must satisfy
    // the complete schema.
    {
        auto& table = database.getTable("employees");

        auto replacement = table.rows();

        replacement[1][0] = int64_t{1};

        bool rejected = false;

        try {
            table.replaceRows(replacement);
        }
        catch (const invalid_argument&) {
            rejected = true;
        }

        check(
            rejected &&
            get<int64_t>(table.rows()[1][0]) == 2,
            "replaceRows rejects duplicate PRIMARY KEY"
        );
    }

    // Test 27: An UPDATE affecting multiple rows
    // must not produce duplicate primary keys.
    check(
        rejectsSQL(
            executor,
            "UPDATE employees SET id = 99;"
        ),
        "Reject multirow UPDATE causing duplicates"
    );

    // Test 28: Failed multirow update is atomic.
    queryCheck(
        executor,
        "Failed multirow UPDATE is atomic",
        "SELECT id FROM employees ORDER BY id;",
        [](const auto& result) {
            return result.rows.size() == 3 &&
                get<int64_t>(result.rows[0][0]) == 1 &&
                get<int64_t>(result.rows[1][0]) == 2 &&
                get<int64_t>(result.rows[2][0]) == 3;
        }
    );

    // Test 29: DELETE releases a unique value.
    runSQL(
        executor,
        "DELETE FROM employees WHERE id = 2;"
    );

    queryCheck(
        executor,
        "UNIQUE value reusable after DELETE",
        "INSERT INTO employees VALUES "
        "(4, 'John', 'ali@example.com', 3500);",
        [](const auto& result) {
            return result.affectedRows == 1;
        }
    );

    // Test 30: Existing aggregate functionality.
    queryCheck(
        executor,
        "Aggregation remains functional",
        "SELECT COUNT(*), SUM(salary) "
        "FROM employees;",
        [](const auto& result) {
            return result.rows.size() == 1 &&
                get<int64_t>(result.rows[0][0]) == 3 &&
                get<int64_t>(result.rows[0][1]) == 14500;
        }
    );

    cout << "\n===== CONSTRAINT TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
