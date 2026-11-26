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

using namespace std;

engine::QueryResult runSQL(
    engine::QueryExecutor& executor,
    const string& sqlText
) {
    sql::Lexer lexer(sqlText);
    sql::Parser parser(lexer.tokenize());

    return executor.execute(parser.parse());
}

bool rejectsSQL(
    engine::QueryExecutor& executor,
    const string& sqlText
) {
    try {
        (void)runSQL(executor, sqlText);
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
                     const string& name) {
        cout << (condition ? "[PASS] " : "[FAIL] ")
             << name << '\n';

        if (condition) {
            ++passed;
        }
        else {
            ++failed;
        }
    };

    db::Database database;
    engine::QueryExecutor executor(database);

    // Test 1: CREATE TABLE.
    const auto create = runSQL(
        executor,
        "CREATE TABLE students "
        "(id INTEGER, name TEXT, age INTEGER);"
    );

    check(
        database.hasTable("students") &&
        create.message == "Table created successfully.",
        "CREATE TABLE executes successfully"
    );

    // Test 2: INSERT one row.
    const auto firstInsert = runSQL(
        executor,
        "INSERT INTO students VALUES (1, 'Asad', 24);"
    );

    check(
        firstInsert.affectedRows == 1 &&
        database.getTable("students").rowCount() == 1,
        "INSERT adds one row"
    );

    // Add records for subsequent tests.
    runSQL(
        executor,
        "INSERT INTO students VALUES (2, 'Ali', 22);"
    );

    runSQL(
        executor,
        "INSERT INTO students VALUES (3, 'Sara', 23);"
    );

    // Test 3: SELECT all rows and columns.
    const auto all = runSQL(
        executor,
        "SELECT * FROM students;"
    );

    check(
        all.rows.size() == 3 &&
        all.columnNames.size() == 3 &&
        all.columnNames[0] == "id" &&
        all.columnNames[1] == "name" &&
        all.columnNames[2] == "age",
        "SELECT * returns full table"
    );

    // Test 4: Verify retrieved values.
    check(
        get<int64_t>(all.rows[0][0]) == 1 &&
        get<string>(all.rows[0][1]) == "Asad" &&
        get<int64_t>(all.rows[0][2]) == 24,
        "SELECT preserves typed values"
    );

    // Test 5: SELECT projection.
    const auto names = runSQL(
        executor,
        "SELECT name FROM students;"
    );

    check(
        names.rows.size() == 3 &&
        names.columnNames.size() == 1 &&
        names.columnNames[0] == "name" &&
        names.rows[0].size() == 1 &&
        get<string>(names.rows[0][0]) == "Asad",
        "SELECT projects one column"
    );

    // Test 6: Multiple projected columns.
    const auto projection = runSQL(
        executor,
        "SELECT age, name FROM students;"
    );

    check(
        projection.columnNames.size() == 2 &&
        projection.columnNames[0] == "age" &&
        projection.columnNames[1] == "name" &&
        get<int64_t>(projection.rows[0][0]) == 24 &&
        get<string>(projection.rows[0][1]) == "Asad",
        "SELECT preserves projection order"
    );

    // Test 7: Numeric WHERE > comparison.
    const auto older = runSQL(
        executor,
        "SELECT name FROM students WHERE age > 22;"
    );

    check(
        older.rows.size() == 2 &&
        get<string>(older.rows[0][0]) == "Asad" &&
        get<string>(older.rows[1][0]) == "Sara",
        "WHERE greater-than filters correctly"
    );

    // Test 8: Equality comparison.
    const auto equal = runSQL(
        executor,
        "SELECT * FROM students WHERE id = 2;"
    );

    check(
        equal.rows.size() == 1 &&
        get<string>(equal.rows[0][1]) == "Ali",
        "WHERE equality filters correctly"
    );

    // Test 9: Less-than comparison.
    const auto younger = runSQL(
        executor,
        "SELECT name FROM students WHERE age < 23;"
    );

    check(
        younger.rows.size() == 1 &&
        get<string>(younger.rows[0][0]) == "Ali",
        "WHERE less-than filters correctly"
    );

    // Test 10: Greater-or-equal comparison.
    const auto greaterEqual = runSQL(
        executor,
        "SELECT name FROM students WHERE age >= 23;"
    );

    check(
        greaterEqual.rows.size() == 2,
        "WHERE greater-or-equal works"
    );

    // Test 11: Less-or-equal comparison.
    const auto lessEqual = runSQL(
        executor,
        "SELECT name FROM students WHERE age <= 22;"
    );

    check(
        lessEqual.rows.size() == 1 &&
        get<string>(lessEqual.rows[0][0]) == "Ali",
        "WHERE less-or-equal works"
    );

    // Test 12: Not-equal comparison.
    const auto notEqual = runSQL(
        executor,
        "SELECT name FROM students WHERE age != 22;"
    );

    check(
        notEqual.rows.size() == 2,
        "WHERE not-equal works"
    );

    // Test 13: Text equality.
    const auto byName = runSQL(
        executor,
        "SELECT age FROM students WHERE name = 'Sara';"
    );

    check(
        byName.rows.size() == 1 &&
        get<int64_t>(byName.rows[0][0]) == 23,
        "WHERE supports TEXT equality"
    );

    // Test 14: Zero matches.
    const auto noMatches = runSQL(
        executor,
        "SELECT * FROM students WHERE age > 100;"
    );

    check(
        noMatches.rows.empty() &&
        noMatches.columnNames.size() == 3 &&
        noMatches.affectedRows == 0,
        "SELECT handles zero matching rows"
    );

    // Test 15: Duplicate table name.
    check(
        rejectsSQL(
            executor,
            "CREATE TABLE students (id INTEGER);"
        ),
        "Reject duplicate table creation"
    );

    // Test 16: Unknown table.
    check(
        rejectsSQL(
            executor,
            "SELECT * FROM employees;"
        ),
        "Reject SELECT from unknown table"
    );

    // Test 17: Unknown selected column.
    check(
        rejectsSQL(
            executor,
            "SELECT salary FROM students;"
        ),
        "Reject unknown projected column"
    );

    // Test 18: Unknown WHERE column.
    check(
        rejectsSQL(
            executor,
            "SELECT * FROM students WHERE salary > 10;"
        ),
        "Reject unknown WHERE column"
    );

    // Test 19: WHERE type mismatch.
    check(
        rejectsSQL(
            executor,
            "SELECT * FROM students WHERE age = 'old';"
        ),
        "Reject INTEGER/TEXT comparison mismatch"
    );

    // Test 20: Invalid INSERT type.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO students VALUES "
            "('bad', 'Test', 20);"
        ),
        "Reject INSERT with incompatible types"
    );

    // Test 21: Invalid INSERT value count.
    check(
        rejectsSQL(
            executor,
            "INSERT INTO students VALUES (4, 'Test');"
        ),
        "Reject INSERT with missing values"
    );

    // Test 22: Invalid insertion preserves rows.
    check(
        database.getTable("students").rowCount() == 3,
        "Failed INSERT preserves existing data"
    );

    // Test 23: Empty table SELECT.
    runSQL(
        executor,
        "CREATE TABLE empty_table (id INTEGER);"
    );

    const auto empty = runSQL(
        executor,
        "SELECT * FROM empty_table;"
    );

    check(
        empty.rows.empty() &&
        empty.columnNames.size() == 1 &&
        empty.columnNames[0] == "id",
        "SELECT supports empty tables"
    );

    // Test 24: A valid command works after errors.
    const auto recovered = runSQL(
        executor,
        "SELECT name FROM students WHERE id = 1;"
    );

    check(
        recovered.rows.size() == 1 &&
        get<string>(recovered.rows[0][0]) == "Asad",
        "Executor remains usable after errors"
    );

    // Test 25: TEXT comparison using ordering.
    const auto textGreater = runSQL(
        executor,
        "SELECT name FROM students WHERE name > 'Ali';"
    );

    check(
        textGreater.rows.size() == 2 &&
        get<string>(textGreater.rows[0][0]) == "Asad" &&
        get<string>(textGreater.rows[1][0]) == "Sara",
        "WHERE supports TEXT ordering"
    );

    cout << "\n===== QUERY EXECUTOR TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
