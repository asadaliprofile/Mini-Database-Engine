#include "db/Database.h"
#include "db/Value.h"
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

    auto rejectCheck = [&](
        engine::QueryExecutor& executor,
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

    db::Database database;
    engine::QueryExecutor executor(database);

    runSQL(executor,
        "CREATE TABLE students "
        "(id INTEGER, name TEXT, course_id INTEGER);");

    runSQL(executor,
        "CREATE TABLE courses "
        "(id INTEGER, title TEXT);");

    runSQL(executor,
        "INSERT INTO students VALUES (1, 'Asad', 101);");
    runSQL(executor,
        "INSERT INTO students VALUES (2, 'Ali', 102);");
    runSQL(executor,
        "INSERT INTO students VALUES (3, 'Sara', 101);");
    runSQL(executor,
        "INSERT INTO students VALUES (4, 'John', 999);");

    runSQL(executor,
        "INSERT INTO courses "
        "VALUES (101, 'Database Systems');");
    runSQL(executor,
        "INSERT INTO courses "
        "VALUES (102, 'Operating Systems');");

    const string innerQuery =
        "SELECT students.name, courses.title "
        "FROM students INNER JOIN courses "
        "ON students.course_id = courses.id;";

    const string leftQuery =
        "SELECT students.name, courses.title "
        "FROM students LEFT JOIN courses "
        "ON students.course_id = courses.id;";

    // 1. Lexer understands qualified names.
    {
        sql::Lexer lexer("students.name");
        const auto tokens = lexer.tokenize();

        check(
            tokens.size() == 4 &&
            tokens[0].text == "students" &&
            tokens[1].text == "." &&
            tokens[2].text == "name",
            "Lexer recognizes qualified names"
        );
    }

    // 2. Parser recognizes INNER JOIN.
    {
        sql::Lexer lexer(innerQuery);
        sql::Parser parser(lexer.tokenize());
        const auto parsed = parser.parse();

        const auto& statement =
            get<sql::SelectStatement>(parsed);

        check(
            statement.join.has_value() &&
            statement.join->type ==
                sql::JoinType::Inner &&
            statement.join->rightTable == "courses",
            "Parser recognizes INNER JOIN"
        );
    }

    // 3. Parser recognizes LEFT JOIN.
    {
        sql::Lexer lexer(leftQuery);
        sql::Parser parser(lexer.tokenize());
        const auto parsed = parser.parse();

        const auto& statement =
            get<sql::SelectStatement>(parsed);

        check(
            statement.join.has_value() &&
            statement.join->type ==
                sql::JoinType::Left,
            "Parser recognizes LEFT JOIN"
        );
    }

    // 4. INNER JOIN excludes unmatched left rows.
    queryCheck(executor,
        "INNER JOIN returns matching rows",
        innerQuery,
        [](const auto& r) {
            return r.rows.size() == 3 &&
                get<string>(r.rows[0][0]) == "Asad" &&
                get<string>(r.rows[1][0]) == "Ali" &&
                get<string>(r.rows[2][0]) == "Sara";
        }
    );

    // 5. Joined columns contain correct values.
    queryCheck(executor,
        "INNER JOIN retrieves right-side values",
        innerQuery,
        [](const auto& r) {
            return r.rows.size() == 3 &&
                get<string>(r.rows[0][1]) ==
                    "Database Systems" &&
                get<string>(r.rows[1][1]) ==
                    "Operating Systems";
        }
    );

    // 6. LEFT JOIN preserves every left row.
    queryCheck(executor,
        "LEFT JOIN preserves unmatched rows",
        leftQuery,
        [](const auto& r) {
            return r.rows.size() == 4 &&
                get<string>(r.rows[3][0]) == "John";
        }
    );

    // 7. LEFT JOIN creates NULL for missing match.
    queryCheck(executor,
        "LEFT JOIN produces NULL values",
        leftQuery,
        [](const auto& r) {
            return r.rows.size() == 4 &&
                holds_alternative<std::monostate>(
                    r.rows[3][1]
                );
        }
    );

    // 8. SELECT * includes both table schemas.
    queryCheck(executor,
        "JOIN SELECT * returns all columns",
        "SELECT * FROM students INNER JOIN courses "
        "ON students.course_id = courses.id;",
        [](const auto& r) {
            return r.rows.size() == 3 &&
                r.columnNames.size() == 5 &&
                r.columnNames[0] == "students.id" &&
                r.columnNames[3] == "courses.id";
        }
    );

    // 9. Unambiguous names work unqualified.
    queryCheck(executor,
        "Unqualified unique column names",
        "SELECT name, title FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id;",
        [](const auto& r) {
            return r.rows.size() == 3 &&
                get<string>(r.rows[0][0]) == "Asad";
        }
    );

    // 10. Ambiguous column names are rejected.
    rejectCheck(executor,
        "Reject ambiguous SELECT column",
        "SELECT id FROM students JOIN courses "
        "ON students.course_id = courses.id;"
    );

    // 11. Filter on the left table.
    queryCheck(executor,
        "JOIN WHERE on left table",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id "
        "WHERE students.id > 1;",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 12. Filter on the right table.
    queryCheck(executor,
        "JOIN WHERE on right table",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id "
        "WHERE courses.id = 101;",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 13. Combined boolean filters.
    queryCheck(executor,
        "JOIN with AND and OR",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id "
        "WHERE students.id = 1 OR "
        "(students.id > 1 AND courses.id = 101);",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 14. JOIN with ORDER BY and LIMIT.
    queryCheck(executor,
        "JOIN ORDER BY and LIMIT",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id "
        "ORDER BY students.id DESC LIMIT 2;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<string>(r.rows[0][0]) == "Sara" &&
                get<string>(r.rows[1][0]) == "Ali";
        }
    );

    // 15. JOIN with DISTINCT.
    queryCheck(executor,
        "JOIN DISTINCT removes duplicates",
        "SELECT DISTINCT courses.title "
        "FROM students JOIN courses "
        "ON students.course_id = courses.id;",
        [](const auto& r) {
            return r.rows.size() == 2;
        }
    );

    // 16. Reject a missing right-hand table.
    rejectCheck(executor,
        "Reject JOIN with unknown table",
        "SELECT * FROM students JOIN missing "
        "ON students.course_id = missing.id;"
    );

    // 17. Reject a missing ON column.
    rejectCheck(executor,
        "Reject JOIN with unknown ON column",
        "SELECT * FROM students JOIN courses "
        "ON students.unknown = courses.id;"
    );

    // 18. Reject comparing two columns
    // from the same table in ON.
    rejectCheck(executor,
        "Reject same-table ON comparison",
        "SELECT * FROM students JOIN courses "
        "ON students.id = students.course_id;"
    );

    // 19. Reject unsupported multiple JOINs.
    rejectCheck(executor,
        "Reject multiple JOINs",
        "SELECT * FROM students JOIN courses "
        "ON students.course_id = courses.id "
        "JOIN courses ON students.id = courses.id;"
    );

    // 20. Reject unsupported self-JOINs.
    rejectCheck(executor,
        "Reject self-JOIN without aliases",
        "SELECT * FROM students JOIN students "
        "ON students.id = students.course_id;"
    );

    // 21. Reverse ON operands should work.
    queryCheck(executor,
        "JOIN supports reversed ON operands",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON courses.id = students.course_id;",
        [](const auto& r) {
            return r.rows.size() == 3;
        }
    );

    // 22. LEFT OUTER JOIN is accepted.
    queryCheck(executor,
        "LEFT OUTER JOIN synonym",
        "SELECT students.name FROM students "
        "LEFT OUTER JOIN courses "
        "ON students.course_id = courses.id;",
        [](const auto& r) {
            return r.rows.size() == 4;
        }
    );

    // 23. Reject ambiguous ORDER BY.
    rejectCheck(executor,
        "Reject ambiguous ORDER BY",
        "SELECT students.name FROM students "
        "JOIN courses "
        "ON students.course_id = courses.id "
        "ORDER BY id;"
    );

    // 24. Reject incompatible join key types.
    rejectCheck(executor,
        "Reject incompatible JOIN key types",
        "SELECT * FROM students JOIN courses "
        "ON students.name = courses.id;"
    );

    // 25. Existing single-table SELECT works.
    queryCheck(executor,
        "Single-table SELECT remains functional",
        "SELECT name FROM students "
        "WHERE id = 1;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "Asad";
        }
    );

    // 26. Existing UPDATE still works.
    queryCheck(executor,
        "UPDATE remains functional",
        "UPDATE students SET course_id = 102 "
        "WHERE id = 4;",
        [](const auto& r) {
            return r.affectedRows == 1;
        }
    );

    // 27. Updated records participate in JOINs.
    queryCheck(executor,
        "JOIN reflects previous UPDATE",
        innerQuery,
        [](const auto& r) {
            return r.rows.size() == 4 &&
                get<string>(r.rows[3][0]) == "John";
        }
    );

    cout << "\n===== JOIN TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
