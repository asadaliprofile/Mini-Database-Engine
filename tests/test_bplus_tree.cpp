#include "db/BPlusTree.h"
#include "db/Database.h"
#include "db/Table.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <algorithm>
#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <numeric>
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

int main() {
    int passed = 0;
    int failed = 0;

    auto test = [&](const string& name,
                    const function<bool()>& check) {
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

    db::BPlusTree tree(3);

    test("New tree is empty", [&] {
        return tree.empty() &&
               tree.uniqueKeyCount() == 0;
    });

    test("Empty tree lookup", [&] {
        return tree.find(int64_t{10}).empty();
    });

    test("Empty tree range", [&] {
        return tree.range(
            int64_t{1}, int64_t{10}
        ).empty();
    });

    tree.insert(int64_t{10}, 0);
    tree.insert(int64_t{20}, 1);
    tree.insert(int64_t{30}, 2);

    test("Insert three unique keys", [&] {
        return tree.uniqueKeyCount() == 3 &&
               tree.find(int64_t{20}) ==
                   vector<size_t>{1};
    });

    tree.insert(int64_t{40}, 3);

    test("Leaf splits when full", [&] {
        return tree.height() == 2 &&
               tree.find(int64_t{40}) ==
                   vector<size_t>{3};
    });

    test("Lookup left of split", [&] {
        return tree.find(int64_t{10}) ==
               vector<size_t>{0};
    });

    test("Lookup right of split", [&] {
        return tree.find(int64_t{30}) ==
               vector<size_t>{2};
    });

    test("Missing key returns empty result", [&] {
        return tree.find(int64_t{99}).empty();
    });

    test("Range spans linked leaves", [&] {
        return tree.range(
            int64_t{20}, int64_t{40}
        ) == vector<size_t>({1, 2, 3});
    });

    test("Range boundaries are inclusive", [&] {
        return tree.range(
            int64_t{20}, int64_t{20}
        ) == vector<size_t>{1};
    });

    test("Reversed range is empty", [&] {
        return tree.range(
            int64_t{40}, int64_t{10}
        ).empty();
    });

    tree.insert(int64_t{20}, 99);

    test("Duplicate keys retain row positions", [&] {
        return tree.find(int64_t{20}) ==
               vector<size_t>({1, 99}) &&
               tree.uniqueKeyCount() == 4;
    });

    test("Range includes duplicate positions", [&] {
        return tree.range(
            int64_t{20}, int64_t{20}
        ) == vector<size_t>({1, 99});
    });

    db::BPlusTree largeTree(4);

    // Insert keys in descending order to exercise
    // recursive splitting and separator updates.
    for (int64_t key = 600; key >= 1; --key) {
        largeTree.insert(
            key, static_cast<size_t>(key)
        );
    }

    test("Recursive internal splits", [&] {
        return largeTree.height() >= 3 &&
               largeTree.uniqueKeyCount() == 600;
    });

    test("All inserted keys remain searchable", [&] {
        for (int64_t key = 1; key <= 600; ++key) {
            if (largeTree.find(key) !=
                vector<size_t>{
                    static_cast<size_t>(key)
                }) {
                return false;
            }
        }
        return true;
    });

    test("Large range preserves key order", [&] {
        const auto result = largeTree.range(
            int64_t{100}, int64_t{199}
        );

        if (result.size() != 100) {
            return false;
        }

        for (size_t i = 0; i < result.size(); ++i) {
            if (result[i] != i + 100) {
                return false;
            }
        }

        return true;
    });

    db::BPlusTree textTree(3);

    textTree.insert(string{"Sara"}, 2);
    textTree.insert(string{"Ali"}, 1);
    textTree.insert(string{"Asad"}, 0);

    test("TEXT equality lookup", [&] {
        return textTree.find(string{"Ali"}) ==
               vector<size_t>{1};
    });

    test("TEXT range lookup", [&] {
        return textTree.range(
            string{"Ali"}, string{"Sara"}
        ) == vector<size_t>({1, 0, 2});
    });

    test("Reject NULL index keys", [&] {
        try {
            textTree.insert(monostate{}, 7);
        }
        catch (const invalid_argument&) {
            return true;
        }
        return false;
    });

    test("Reject DOUBLE index keys", [&] {
        try {
            textTree.insert(1.5, 7);
        }
        catch (const invalid_argument&) {
            return true;
        }
        return false;
    });

    db::Database database;
    engine::QueryExecutor executor(database);

    runSQL(executor,
        "CREATE TABLE employees ("
        "id INTEGER PRIMARY KEY, "
        "name TEXT NOT NULL, "
        "salary INTEGER);");

    auto& table = database.getTable("employees");

    test("Primary-key index created automatically", [&] {
        return table.hasIndex("id") &&
               !table.hasIndex("salary");
    });

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(1, 'Asad', 5000);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(2, 'Ali', 4000);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(3, 'Sara', 6000);");

    test("Index maintained after INSERT", [&] {
        const auto positions =
            table.indexedLookup("id", int64_t{2});

        return positions.has_value() &&
               *positions == vector<size_t>{1};
    });

    table.createIndex("salary");

    test("Create index over existing records", [&] {
        const auto positions = table.indexedLookup(
            "salary", int64_t{6000}
        );

        return table.hasIndex("salary") &&
               positions.has_value() &&
               *positions == vector<size_t>{2};
    });

    test("Missing index returns nullopt", [&] {
        return !table.indexedLookup(
            "name", string{"Asad"}
        ).has_value();
    });

    test("Indexed range finds matching rows", [&] {
        const auto positions = table.indexedRange(
            "salary", int64_t{4000}, int64_t{5000}
        );

        return positions.has_value() &&
               *positions == vector<size_t>({1, 0});
    });

    runSQL(executor,
        "UPDATE employees SET salary = 7000 "
        "WHERE id = 1;");

    test("Index rebuilt after UPDATE", [&] {
        const auto oldPositions = table.indexedLookup(
            "salary", int64_t{5000}
        );

        const auto newPositions = table.indexedLookup(
            "salary", int64_t{7000}
        );

        return oldPositions.has_value() &&
               oldPositions->empty() &&
               newPositions.has_value() &&
               *newPositions == vector<size_t>{0};
    });

    runSQL(executor,
        "DELETE FROM employees WHERE id = 2;");

    test("Index rebuilt after DELETE", [&] {
        const auto deleted = table.indexedLookup(
            "id", int64_t{2}
        );

        const auto remaining = table.indexedLookup(
            "id", int64_t{3}
        );

        return deleted.has_value() &&
               deleted->empty() &&
               remaining.has_value() &&
               *remaining == vector<size_t>{1};
    });

    test("Duplicate index creation rejected", [&] {
        try {
            table.createIndex("salary");
        }
        catch (const invalid_argument&) {
            return true;
        }
        return false;
    });

    test("Unknown column index rejected", [&] {
        try {
            table.createIndex("missing");
        }
        catch (const invalid_argument&) {
            return true;
        }
        return false;
    });

    test("Existing SQL queries still work", [&] {
        const auto result = runSQL(
            executor,
            "SELECT COUNT(*), MAX(salary) "
            "FROM employees;"
        );

        return result.rows.size() == 1 &&
               get<int64_t>(result.rows[0][0]) == 2 &&
               get<int64_t>(result.rows[0][1]) == 7000;
    });

    cout << "\n===== B+ TREE TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
