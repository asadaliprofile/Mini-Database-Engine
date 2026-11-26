#include "db/Database.h"
#include "engine/QueryExecutor.h"
#include "engine/QueryPlanner.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <cstdint>
#include <exception>
#include <functional>
#include <iostream>
#include <string>
#include <variant>
#include <vector>

using namespace std;

sql::Statement parseSQL(const string& query) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());
    return parser.parse();
}

engine::QueryResult runSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    return executor.execute(parseSQL(query));
}

engine::QueryPlan planSQL(
    const db::Table& table,
    const string& query
) {
    const auto statement = parseSQL(query);

    return engine::QueryPlanner::choose(
        table,
        get<sql::SelectStatement>(statement)
    );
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

    runSQL(
        executor,
        "CREATE TABLE employees ("
        "id INTEGER PRIMARY KEY, "
        "name TEXT NOT NULL, "
        "department TEXT, "
        "salary INTEGER);"
    );

    // Create enough data for useful index decisions.
    for (int i = 1; i <= 20; ++i) {
        const string department =
            i % 2 == 0 ? "IT" : "HR";

        const int salary =
            3000 + (i % 4) * 1000;

        const string query =
            "INSERT INTO employees VALUES (" +
            to_string(i) + ", 'Employee" +
            to_string(i) + "', '" +
            department + "', " +
            to_string(salary) + ");";

        runSQL(executor, query);
    }

    auto& table = database.getTable("employees");

    test("Primary-key index is available", [&] {
        return table.hasIndex("id");
    });

    test("Equality condition selects index lookup", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees WHERE id = 7;"
        );

        return plan.accessPath ==
                   engine::AccessPath::IndexLookup &&
               plan.rowPositions ==
                   vector<size_t>{6};
    });

    test("Indexed equality returns correct row", [&] {
        const auto result = runSQL(
            executor,
            "SELECT name FROM employees WHERE id = 7;"
        );

        return result.rows.size() == 1 &&
               get<string>(result.rows[0][0]) ==
                   "Employee7";
    });

    test("Unindexed condition selects table scan", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees "
            "WHERE name = 'Employee7';"
        );

        return plan.accessPath ==
               engine::AccessPath::TableScan;
    });

    test("Table scan still returns correct rows", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees "
            "WHERE name = 'Employee7';"
        );

        return result.rows.size() == 1 &&
               get<int64_t>(result.rows[0][0]) == 7;
    });

    test("Indexed >= condition uses range", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees WHERE id >= 18;"
        );

        return plan.accessPath ==
                   engine::AccessPath::IndexRange &&
               plan.rowPositions ==
                   vector<size_t>({17, 18, 19});
    });

    test("Indexed >= query returns all matches", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees WHERE id >= 18;"
        );

        return result.rows.size() == 3 &&
               get<int64_t>(result.rows[0][0]) == 18 &&
               get<int64_t>(result.rows[2][0]) == 20;
    });

    test("Strict > excludes the boundary", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees WHERE id > 18;"
        );

        return result.rows.size() == 2 &&
               get<int64_t>(result.rows[0][0]) == 19 &&
               get<int64_t>(result.rows[1][0]) == 20;
    });

    test("Strict < excludes the boundary", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees WHERE id < 3;"
        );

        return result.rows.size() == 2 &&
               get<int64_t>(result.rows[0][0]) == 1 &&
               get<int64_t>(result.rows[1][0]) == 2;
    });

    test("Indexed <= includes the boundary", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees WHERE id <= 3;"
        );

        return result.rows.size() == 3 &&
               get<int64_t>(result.rows[2][0]) == 3;
    });

    test("OR conditions use table scan", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees "
            "WHERE id = 1 OR name = 'Employee20';"
        );

        return plan.accessPath ==
               engine::AccessPath::TableScan;
    });

    test("OR query preserves both branches", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees "
            "WHERE id = 1 OR name = 'Employee20';"
        );

        return result.rows.size() == 2 &&
               get<int64_t>(result.rows[0][0]) == 1 &&
               get<int64_t>(result.rows[1][0]) == 20;
    });

    test("Missing indexed key returns no rows", [&] {
        const auto result = runSQL(
            executor,
            "SELECT * FROM employees WHERE id = 999;"
        );

        return result.rows.empty();
    });

    test("Not-equal condition uses table scan", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees WHERE id != 5;"
        );

        return plan.accessPath ==
               engine::AccessPath::TableScan;
    });

    table.createIndex("salary");

    test("Secondary index is available", [&] {
        return table.hasIndex("salary");
    });

    test("Secondary index supports duplicates", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees "
            "WHERE salary = 5000;"
        );

        return plan.accessPath ==
                   engine::AccessPath::IndexLookup &&
               plan.rowPositions.size() == 5;
    });

    test("Planner chooses narrower AND predicate", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees "
            "WHERE id >= 10 AND salary = 5000;"
        );

        return plan.accessPath ==
                   engine::AccessPath::IndexLookup &&
               plan.rowPositions.size() == 5;
    });

    test("AND query applies complete WHERE", [&] {
        const auto result = runSQL(
            executor,
            "SELECT id FROM employees "
            "WHERE id >= 10 AND salary = 5000;"
        );

        return result.rows.size() == 3 &&
               get<int64_t>(result.rows[0][0]) == 10 &&
               get<int64_t>(result.rows[1][0]) == 14 &&
               get<int64_t>(result.rows[2][0]) == 18;
    });

    table.createIndex("name");

    test("TEXT equality uses an index", [&] {
        const auto plan = planSQL(
            table,
            "SELECT * FROM employees "
            "WHERE name = 'Employee19';"
        );

        return plan.accessPath ==
                   engine::AccessPath::IndexLookup &&
               plan.rowPositions ==
                   vector<size_t>{18};
    });

    test("EXPLAIN reports indexed access", [&] {
        const auto statement = parseSQL(
            "SELECT * FROM employees WHERE id = 7;"
        );

        const string explanation =
            engine::QueryPlanner::explain(
                database,
                get<sql::SelectStatement>(statement)
            );

        return explanation.find("INDEX LOOKUP") !=
               string::npos;
    });

    test("EXPLAIN reports table scan", [&] {
        const auto statement = parseSQL(
            "SELECT * FROM employees "
            "WHERE department = 'HR';"
        );

        const string explanation =
            engine::QueryPlanner::explain(
                database,
                get<sql::SelectStatement>(statement)
            );

        return explanation.find("TABLE SCAN") !=
               string::npos;
    });

    // Verify that indexes remain correct after changes.
    runSQL(
        executor,
        "UPDATE employees SET id = 27 WHERE id = 7;"
    );

    test("Index updated after key modification", [&] {
        const auto oldRows = runSQL(
            executor,
            "SELECT * FROM employees WHERE id = 7;"
        );

        const auto newRows = runSQL(
            executor,
            "SELECT name FROM employees WHERE id = 27;"
        );

        return oldRows.rows.empty() &&
               newRows.rows.size() == 1 &&
               get<string>(newRows.rows[0][0]) ==
                   "Employee7";
    });

    runSQL(
        executor,
        "DELETE FROM employees WHERE id = 3;"
    );

    test("Index positions remain valid after DELETE", [&] {
        const auto result = runSQL(
            executor,
            "SELECT name FROM employees WHERE id = 20;"
        );

        return result.rows.size() == 1 &&
               get<string>(result.rows[0][0]) ==
                   "Employee20";
    });

    // Exercise hash joins and duplicate right-side keys.
    runSQL(
        executor,
        "CREATE TABLE courses "
        "(id INTEGER, title TEXT);"
    );

    runSQL(
        executor,
        "CREATE TABLE students "
        "(id INTEGER PRIMARY KEY, course_id INTEGER);"
    );

    runSQL(
        executor,
        "INSERT INTO courses VALUES (101, 'Database');"
    );

    runSQL(
        executor,
        "INSERT INTO courses VALUES (101, 'Databases Lab');"
    );

    runSQL(
        executor,
        "INSERT INTO courses VALUES (102, 'Networks');"
    );

    runSQL(
        executor,
        "INSERT INTO students VALUES (1, 101);"
    );

    runSQL(
        executor,
        "INSERT INTO students VALUES (2, 102);"
    );

    runSQL(
        executor,
        "INSERT INTO students VALUES (3, 999);"
    );

    test("Hash INNER JOIN preserves duplicate matches", [&] {
        const auto result = runSQL(
            executor,
            "SELECT students.id, courses.title "
            "FROM students INNER JOIN courses "
            "ON students.course_id = courses.id;"
        );

        return result.rows.size() == 3 &&
               get<int64_t>(result.rows[0][0]) == 1 &&
               get<int64_t>(result.rows[1][0]) == 1 &&
               get<int64_t>(result.rows[2][0]) == 2;
    });

    test("Hash LEFT JOIN preserves unmatched rows", [&] {
        const auto result = runSQL(
            executor,
            "SELECT students.id, courses.title "
            "FROM students LEFT JOIN courses "
            "ON students.course_id = courses.id;"
        );

        return result.rows.size() == 4 &&
               get<int64_t>(result.rows[3][0]) == 3 &&
               holds_alternative<monostate>(
                   result.rows[3][1]
               );
    });

    test("EXPLAIN identifies hash JOIN", [&] {
        const auto statement = parseSQL(
            "SELECT * FROM students JOIN courses "
            "ON students.course_id = courses.id;"
        );

        const string explanation =
            engine::QueryPlanner::explain(
                database,
                get<sql::SelectStatement>(statement)
            );

        return explanation.find("HASH JOIN") !=
               string::npos;
    });

    cout << "\n===== QUERY PLANNER TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
