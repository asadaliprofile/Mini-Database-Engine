#include "db/Database.h"

#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace std;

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

    database.createTable(
        "students",
        {
            {"id", db::ColumnType::Integer},
            {"name", db::ColumnType::Text}
        }
    );

    // Test 1
    check(
        database.hasTable("students"),
        "Table creation"
    );

    // Test 2
    check(
        !database.hasTable("missing"),
        "Missing table detection"
    );

    auto& students =
        database.getTable("students");

    students.insert({
        int64_t{1},
        string{"Asad"}
    });

    // Test 3
    check(
        students.rowCount() == 1,
        "Insert one row"
    );

    // Test 4
    check(
        get<int64_t>(students.rows()[0][0]) == 1 &&
        get<string>(students.rows()[0][1]) == "Asad",
        "Retrieve inserted values"
    );

    // Test 5
    bool rejectedType = false;

    try {
        students.insert({
            string{"Invalid"},
            int64_t{25}
        });
    }
    catch (const invalid_argument&) {
        rejectedType = true;
    }

    check(
        rejectedType,
        "Reject incorrect column types"
    );

    // Test 6
    bool rejectedCount = false;

    try {
        students.insert({
            int64_t{2}
        });
    }
    catch (const invalid_argument&) {
        rejectedCount = true;
    }

    check(
        rejectedCount,
        "Reject incorrect number of columns"
    );

    // Test 7
    check(
        students.rowCount() == 1,
        "Invalid insert preserves existing rows"
    );

    // Test 8
    bool rejectedDuplicateTable = false;

    try {
        database.createTable(
            "students",
            {{"id", db::ColumnType::Integer}}
        );
    }
    catch (const invalid_argument&) {
        rejectedDuplicateTable = true;
    }

    check(
        rejectedDuplicateTable,
        "Reject duplicate table names"
    );

    // Test 9
    bool rejectedDuplicateColumn = false;

    try {
        database.createTable(
            "invalid",
            {
                {"id", db::ColumnType::Integer},
                {"id", db::ColumnType::Text}
            }
        );
    }
    catch (const invalid_argument&) {
        rejectedDuplicateColumn = true;
    }

    check(
        rejectedDuplicateColumn &&
        !database.hasTable("invalid"),
        "Reject duplicate column names"
    );

    // Test 10
    bool missingTableThrows = false;

    try {
        (void)database.getTable("unknown");
    }
    catch (const out_of_range&) {
        missingTableThrows = true;
    }

    check(
        missingTableThrows,
        "Missing table throws an exception"
    );

    cout << "\n===== DATABASE CORE TESTS =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
