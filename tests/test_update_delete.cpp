
#include "db/Database.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <variant>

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

    auto check = [&](bool condition,
                     const string& description) {
        cout << (condition ? "[PASS] " : "[FAIL] ")
             << description << '\n';

        if (condition) ++passed;
        else ++failed;
    };

    db::Database database;
    engine::QueryExecutor executor(database);

    runSQL(executor,
        "CREATE TABLE students "
        "(id INTEGER, name TEXT, age INTEGER);");

    runSQL(executor,
        "INSERT INTO students VALUES (1, 'Asad', 24);");

    runSQL(executor,
        "INSERT INTO students VALUES (2, 'Ali', 22);");

    runSQL(executor,
        "INSERT INTO students VALUES (3, 'Sara', 23);");

    runSQL(executor,
        "INSERT INTO students VALUES (4, 'John', 20);");

    // Test 1: Parse UPDATE into the correct AST type.
    {
        const auto result = [] {
            sql::Lexer lexer(
                "UPDATE students SET age = 25 WHERE id = 1;"
            );
            sql::Parser parser(lexer.tokenize());
            return parser.parse();
        }();

        check(
            holds_alternative<sql::UpdateStatement>(result),
            "Parser recognizes UPDATE"
        );
    }

    // Test 2: Update one matching row.
    {
        const auto result = runSQL(
            executor,
            "UPDATE students SET age = 25 WHERE id = 1;"
        );

        const auto selected = runSQL(
            executor,
            "SELECT age FROM students WHERE id = 1;"
        );

        check(
            result.affectedRows == 1 &&
            selected.rows.size() == 1 &&
            get<int64_t>(selected.rows[0][0]) == 25,
            "UPDATE modifies one matching row"
        );
    }

    // Test 3: Nonmatching rows remain unchanged.
    {
        const auto selected = runSQL(
            executor,
            "SELECT age FROM students WHERE id = 2;"
        );

        check(
            selected.rows.size() == 1 &&
            get<int64_t>(selected.rows[0][0]) == 22,
            "UPDATE preserves nonmatching rows"
        );
    }

    // Test 4: Update multiple matching rows.
    {
        const auto result = runSQL(
            executor,
            "UPDATE students SET age = 30 WHERE age < 24;"
        );

        const auto selected = runSQL(
            executor,
            "SELECT name FROM students WHERE age = 30;"
        );

        check(
            result.affectedRows == 3 &&
            selected.rows.size() == 3,
            "UPDATE modifies multiple rows"
        );
    }

    // Test 5: UPDATE without WHERE.
    {
        const auto result = runSQL(
            executor,
            "UPDATE students SET age = 40;"
        );

        const auto selected = runSQL(
            executor,
            "SELECT id FROM students WHERE age = 40;"
        );

        check(
            result.affectedRows == 4 &&
            selected.rows.size() == 4,
            "UPDATE without WHERE modifies all rows"
        );
    }

    // Test 6: Update a TEXT column.
    {
        const auto result = runSQL(
            executor,
            "UPDATE students SET name = 'Alex' "
            "WHERE id = 2;"
        );

        const auto selected = runSQL(
            executor,
            "SELECT name FROM students WHERE id = 2;"
        );

        check(
            result.affectedRows == 1 &&
            get<string>(selected.rows[0][0]) == "Alex",
            "UPDATE supports TEXT values"
        );
    }

    // Test 7: UPDATE with zero matches.
    {
        const auto result = runSQL(
            executor,
            "UPDATE students SET age = 99 WHERE id = 999;"
        );

        check(
            result.affectedRows == 0 &&
            database.getTable("students").rowCount() == 4,
            "UPDATE handles zero matching rows"
        );
    }

    // Test 8: Reject unknown SET column.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET salary = 100;"
        ),
        "Reject unknown UPDATE target column"
    );

    // Test 9: Reject invalid SET type.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET age = 'old';"
        ),
        "Reject UPDATE type mismatch"
    );

    // Test 10: Reject unknown WHERE column.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET age = 50 "
            "WHERE salary > 10;"
        ),
        "Reject unknown UPDATE WHERE column"
    );

    // Test 11: Reject WHERE type mismatch.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET age = 50 "
            "WHERE id = 'one';"
        ),
        "Reject UPDATE WHERE type mismatch"
    );

    // Test 12: Failed UPDATE preserves all rows.
    {
        const auto selected = runSQL(
            executor,
            "SELECT age FROM students;"
        );

        bool allUnchanged = selected.rows.size() == 4;

        for (const auto& row : selected.rows) {
            if (get<int64_t>(row[0]) != 40) {
                allUnchanged = false;
            }
        }

        check(
            allUnchanged,
            "Failed UPDATE preserves existing data"
        );
    }

    // Test 13: Parse DELETE correctly.
    {
        sql::Lexer lexer(
            "DELETE FROM students WHERE id = 1;"
        );

        sql::Parser parser(lexer.tokenize());
        auto statement = parser.parse();

        check(
            holds_alternative<sql::DeleteStatement>(
                statement
            ),
            "Parser recognizes DELETE"
        );
    }

    // Test 14: Delete one row.
    {
        const auto result = runSQL(
            executor,
            "DELETE FROM students WHERE id = 1;"
        );

        const auto selected = runSQL(
            executor,
            "SELECT * FROM students WHERE id = 1;"
        );

        check(
            result.affectedRows == 1 &&
            selected.rows.empty() &&
            database.getTable("students").rowCount() == 3,
            "DELETE removes one matching row"
        );
    }

    // Test 15: Delete with a TEXT condition.
    {
        const auto result = runSQL(
            executor,
            "DELETE FROM students WHERE name = 'Alex';"
        );

        check(
            result.affectedRows == 1 &&
            database.getTable("students").rowCount() == 2,
            "DELETE supports TEXT WHERE conditions"
        );
    }

    // Test 16: DELETE with zero matches.
    {
        const auto result = runSQL(
            executor,
            "DELETE FROM students WHERE id = 999;"
        );

        check(
            result.affectedRows == 0 &&
            database.getTable("students").rowCount() == 2,
            "DELETE handles zero matching rows"
        );
    }

    // Test 17: Reject unknown DELETE table.
    check(
        rejectsSQL(
            executor,
            "DELETE FROM unknown_table;"
        ),
        "Reject DELETE from unknown table"
    );

    // Test 18: Reject invalid WHERE type.
    check(
        rejectsSQL(
            executor,
            "DELETE FROM students WHERE id = 'invalid';"
        ),
        "Reject DELETE WHERE type mismatch"
    );

    // Test 19: Invalid DELETE preserves rows.
    check(
        database.getTable("students").rowCount() == 2,
        "Failed DELETE preserves existing data"
    );

    // Test 20: Reject unsupported multiple SET values.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET age = 20, name = 'Test';"
        ),
        "Reject unsupported multiple SET assignments"
    );

    // Test 21: Reject incomplete DELETE.
    check(
        rejectsSQL(
            executor,
            "DELETE students WHERE id = 1;"
        ),
        "Reject DELETE missing FROM"
    );

    // Test 22: Reject incomplete UPDATE.
    check(
        rejectsSQL(
            executor,
            "UPDATE students SET age WHERE id = 1;"
        ),
        "Reject UPDATE missing equals sign"
    );

    // Test 23: DELETE without WHERE removes all rows.
    {
        const auto result = runSQL(
            executor,
            "DELETE FROM students;"
        );

        check(
            result.affectedRows == 2 &&
            database.getTable("students").rowCount() == 0,
            "DELETE without WHERE clears the table"
        );
    }

    // Test 24: Empty-table UPDATE and DELETE.
    {
        const auto updated = runSQL(
            executor,
            "UPDATE students SET age = 50;"
        );

        const auto deleted = runSQL(
            executor,
            "DELETE FROM students;"
        );

        check(
            updated.affectedRows == 0 &&
            deleted.affectedRows == 0,
            "UPDATE and DELETE handle empty tables"
        );
    }

    // Test 25: Invalid conditions on empty tables
    // must still be rejected.
    check(
        rejectsSQL(
            executor,
            "DELETE FROM students WHERE missing = 1;"
        ) &&
        rejectsSQL(
            executor,
            "UPDATE students SET age = 'bad';"
        ),
        "Validate modifications even on empty tables"
    );

    cout << "\n===== UPDATE/DELETE TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
