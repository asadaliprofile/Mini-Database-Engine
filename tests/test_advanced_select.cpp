#include "db/Database.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <cstdint>
#include <exception>
#include <functional>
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

    auto queryCheck = [&](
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

    auto rejectCheck = [&](
        const string& name,
        const string& query
    ) {
        bool rejected = false;

        try {
            (void)runSQL(executor, query);
        }
        catch (const exception&) {
            rejected = true;
        }

        check(rejected, name);
    };

    runSQL(
        executor,
        "CREATE TABLE students "
        "(id INTEGER, name TEXT, age INTEGER);"
    );

    runSQL(executor,
        "INSERT INTO students VALUES (1, 'Asad', 24);");
    runSQL(executor,
        "INSERT INTO students VALUES (2, 'Ali', 22);");
    runSQL(executor,
        "INSERT INTO students VALUES (3, 'Sara', 23);");
    runSQL(executor,
        "INSERT INTO students VALUES (4, 'John', 22);");
    runSQL(executor,
        "INSERT INTO students VALUES (5, 'Emma', 35);");
    runSQL(executor,
        "INSERT INTO students VALUES (6, 'Mia', 19);");

    // 1. Ascending numeric sorting.
    queryCheck(
        "ORDER BY ASC",
        "SELECT age FROM students ORDER BY age ASC;",
        [](const auto& r) {
            return r.rows.size() == 6 &&
                get<int64_t>(r.rows[0][0]) == 19 &&
                get<int64_t>(r.rows[5][0]) == 35;
        }
    );

    // 2. Descending numeric sorting.
    queryCheck(
        "ORDER BY DESC",
        "SELECT age FROM students ORDER BY age DESC;",
        [](const auto& r) {
            return r.rows.size() == 6 &&
                get<int64_t>(r.rows[0][0]) == 35 &&
                get<int64_t>(r.rows[5][0]) == 19;
        }
    );

    // 3. ORDER BY defaults to ascending.
    queryCheck(
        "ORDER BY default ASC",
        "SELECT age FROM students ORDER BY age;",
        [](const auto& r) {
            return get<int64_t>(r.rows[0][0]) == 19;
        }
    );

    // 4. Equal sort keys preserve input order.
    queryCheck(
        "Stable sorting for equal keys",
        "SELECT id FROM students ORDER BY age ASC;",
        [](const auto& r) {
            return r.rows.size() == 6 &&
                get<int64_t>(r.rows[1][0]) == 2 &&
                get<int64_t>(r.rows[2][0]) == 4;
        }
    );

    // 5. LIMIT returns a maximum row count.
    queryCheck(
        "LIMIT 3",
        "SELECT * FROM students LIMIT 3;",
        [](const auto& r) {
            return r.rows.size() == 3 &&
                r.affectedRows == 3;
        }
    );

    // 6. LIMIT zero returns no rows.
    queryCheck(
        "LIMIT 0",
        "SELECT * FROM students LIMIT 0;",
        [](const auto& r) {
            return r.rows.empty() &&
                r.columnNames.size() == 3;
        }
    );

    // 7. Sort on a non-projected column.
    queryCheck(
        "ORDER BY nonselected column",
        "SELECT name FROM students "
        "ORDER BY age DESC LIMIT 2;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<string>(r.rows[0][0]) == "Emma" &&
                get<string>(r.rows[1][0]) == "Asad";
        }
    );

    // 8. DISTINCT eliminates repeated ages.
    queryCheck(
        "DISTINCT one column",
        "SELECT DISTINCT age FROM students;",
        [](const auto& r) {
            return r.rows.size() == 5;
        }
    );

    // 9. DISTINCT applies to the complete row.
    queryCheck(
        "DISTINCT multiple columns",
        "SELECT DISTINCT age, name FROM students;",
        [](const auto& r) {
            return r.rows.size() == 6;
        }
    );

    // 10. DISTINCT plus descending ORDER BY.
    queryCheck(
        "DISTINCT ORDER BY DESC",
        "SELECT DISTINCT age FROM students "
        "ORDER BY age DESC;",
        [](const auto& r) {
            return r.rows.size() == 5 &&
                get<int64_t>(r.rows[0][0]) == 35 &&
                get<int64_t>(r.rows[4][0]) == 19;
        }
    );

    // 11. DISTINCT restricts ORDER BY to
    // projected columns.
    rejectCheck(
        "Reject DISTINCT ORDER BY hidden column",
        "SELECT DISTINCT name FROM students "
        "ORDER BY age;"
    );

    // 12. Both conditions must be true.
    queryCheck(
        "AND filtering",
        "SELECT name FROM students "
        "WHERE age > 20 AND age < 30;",
        [](const auto& r) {
            return r.rows.size() == 4;
        }
    );

    // 13. Either condition may be true.
    queryCheck(
        "OR filtering",
        "SELECT name FROM students "
        "WHERE age < 20 OR age > 30;",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 14. AND must bind more tightly than OR.
    queryCheck(
        "AND precedence over OR",
        "SELECT id FROM students "
        "WHERE age = 24 OR age = 22 AND id = 4;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<int64_t>(r.rows[0][0]) == 1 &&
                get<int64_t>(r.rows[1][0]) == 4;
        }
    );

    // 15. Parentheses change precedence.
    queryCheck(
        "Parenthesized WHERE expression",
        "SELECT id FROM students "
        "WHERE (age = 24 OR age = 22) AND id > 2;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<int64_t>(r.rows[0][0]) == 4;
        }
    );

    // 16. Nested parentheses.
    queryCheck(
        "Nested boolean parentheses",
        "SELECT id FROM students WHERE "
        "((age < 20 OR age > 30) AND id > 4);",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 17. Combine TEXT and INTEGER conditions.
    queryCheck(
        "Mixed TEXT and INTEGER comparisons",
        "SELECT id FROM students "
        "WHERE name = 'Sara' AND age >= 23;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<int64_t>(r.rows[0][0]) == 3;
        }
    );

    // 18. Unknown column in a nested condition.
    rejectCheck(
        "Reject unknown nested WHERE column",
        "SELECT * FROM students "
        "WHERE age > 20 AND (salary > 10);"
    );

    // 19. Type mismatch in an OR branch.
    rejectCheck(
        "Reject type mismatch in OR",
        "SELECT * FROM students "
        "WHERE age > 20 OR name = 123;"
    );

    // 20. Reject negative limits.
    rejectCheck(
        "Reject negative LIMIT",
        "SELECT * FROM students LIMIT -1;"
    );

    // 21. Reject nonnumeric limits.
    rejectCheck(
        "Reject nonnumeric LIMIT",
        "SELECT * FROM students LIMIT five;"
    );

    // 22. Reject an incomplete AND expression.
    rejectCheck(
        "Reject incomplete AND",
        "SELECT * FROM students WHERE age > 20 AND;"
    );

    // 23. Reject unknown ORDER BY columns.
    rejectCheck(
        "Reject unknown ORDER BY column",
        "SELECT * FROM students ORDER BY salary;"
    );

    // 24. Reject integer overflow in LIMIT.
    rejectCheck(
        "Reject overflowing LIMIT",
        "SELECT * FROM students "
        "LIMIT 999999999999999999999999999;"
    );

    // 25. WHERE + ORDER BY + LIMIT together.
    queryCheck(
        "Combined WHERE ORDER BY LIMIT",
        "SELECT name FROM students "
        "WHERE age >= 22 ORDER BY age DESC LIMIT 2;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<string>(r.rows[0][0]) == "Emma" &&
                get<string>(r.rows[1][0]) == "Asad";
        }
    );

    // 26. Old UPDATE remains functional.
    queryCheck(
        "UPDATE compatibility",
        "UPDATE students SET age = 26 WHERE id = 1;",
        [](const auto& r) {
            return r.affectedRows == 1;
        }
    );

    // 27. Old DELETE remains functional.
    queryCheck(
        "DELETE compatibility",
        "DELETE FROM students WHERE id = 6;",
        [](const auto& r) {
            return r.affectedRows == 1;
        }
    );

    // 28. Existing SELECT * remains functional.
    queryCheck(
        "Basic SELECT backward compatibility",
        "SELECT * FROM students;",
        [](const auto& r) {
            return r.rows.size() == 5 &&
                r.columnNames.size() == 3;
        }
    );

    cout << "\n===== ADVANCED SELECT TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
