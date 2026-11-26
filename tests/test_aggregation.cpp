
#include "db/Database.h"
#include "db/Value.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <cmath>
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

    auto check = [&](bool condition, const string& name) {
        cout << (condition ? "[PASS] " : "[FAIL] ")
             << name << '\n';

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
        "CREATE TABLE employees "
        "(id INTEGER, name TEXT, department TEXT, salary INTEGER);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(1, 'Asad', 'IT', 5000);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(2, 'Ali', 'IT', 4000);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(3, 'Sara', 'IT', 6000);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(4, 'Emma', 'HR', 3500);");

    runSQL(executor,
        "INSERT INTO employees VALUES "
        "(5, 'John', 'HR', 4500);");

    // Test 1: COUNT(*).
    queryCheck(executor, "COUNT all rows",
        "SELECT COUNT(*) FROM employees;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<int64_t>(r.rows[0][0]) == 5;
        });

    // Test 2: COUNT(column).
    queryCheck(executor, "COUNT column values",
        "SELECT COUNT(salary) FROM employees;",
        [](const auto& r) {
            return get<int64_t>(r.rows[0][0]) == 5;
        });

    // Test 3: SUM.
    queryCheck(executor, "SUM salaries",
        "SELECT SUM(salary) FROM employees;",
        [](const auto& r) {
            return get<int64_t>(r.rows[0][0]) == 23000;
        });

    // Test 4: AVG.
    queryCheck(executor, "AVG salaries",
        "SELECT AVG(salary) FROM employees;",
        [](const auto& r) {
            return abs(get<double>(r.rows[0][0]) -
                       4600.0) < 0.0001;
        });

    // Test 5: MIN.
    queryCheck(executor, "MIN salary",
        "SELECT MIN(salary) FROM employees;",
        [](const auto& r) {
            return get<int64_t>(r.rows[0][0]) == 3500;
        });

    // Test 6: MAX.
    queryCheck(executor, "MAX salary",
        "SELECT MAX(salary) FROM employees;",
        [](const auto& r) {
            return get<int64_t>(r.rows[0][0]) == 6000;
        });

    // Test 7: Multiple aggregates.
    queryCheck(executor, "Multiple aggregate expressions",
        "SELECT COUNT(*), MIN(salary), MAX(salary) "
        "FROM employees;",
        [](const auto& r) {
            return r.columnNames.size() == 3 &&
                get<int64_t>(r.rows[0][0]) == 5 &&
                get<int64_t>(r.rows[0][1]) == 3500 &&
                get<int64_t>(r.rows[0][2]) == 6000;
        });

    // Test 8: GROUP BY.
    queryCheck(executor, "GROUP BY department",
        "SELECT department, COUNT(*) "
        "FROM employees GROUP BY department;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<string>(r.rows[0][0]) == "HR" &&
                get<int64_t>(r.rows[0][1]) == 2 &&
                get<string>(r.rows[1][0]) == "IT" &&
                get<int64_t>(r.rows[1][1]) == 3;
        });

    // Test 9: GROUP BY with SUM.
    queryCheck(executor, "Grouped SUM",
        "SELECT department, SUM(salary) "
        "FROM employees GROUP BY department;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<int64_t>(r.rows[0][1]) == 8000 &&
                get<int64_t>(r.rows[1][1]) == 15000;
        });

    // Test 10: GROUP BY with AVG.
    queryCheck(executor, "Grouped AVG",
        "SELECT department, AVG(salary) "
        "FROM employees GROUP BY department;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                abs(get<double>(r.rows[0][1]) -
                    4000.0) < 0.0001 &&
                abs(get<double>(r.rows[1][1]) -
                    5000.0) < 0.0001;
        });

    // Test 11: HAVING.
    queryCheck(executor, "HAVING filters groups",
        "SELECT department, COUNT(*) "
        "FROM employees GROUP BY department "
        "HAVING COUNT(*) > 2;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "IT";
        });

    // Test 12: HAVING with SUM.
    queryCheck(executor, "HAVING SUM comparison",
        "SELECT department, SUM(salary) "
        "FROM employees GROUP BY department "
        "HAVING SUM(salary) > 10000;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<int64_t>(r.rows[0][1]) == 15000;
        });

    // Test 13: WHERE before GROUP BY.
    queryCheck(executor, "WHERE filters before grouping",
        "SELECT department, COUNT(*) "
        "FROM employees WHERE salary > 4500 "
        "GROUP BY department;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "IT" &&
                get<int64_t>(r.rows[0][1]) == 2;
        });

    // Test 14: ORDER BY grouped column.
    queryCheck(executor, "Grouped ORDER BY DESC",
        "SELECT department, COUNT(*) "
        "FROM employees GROUP BY department "
        "ORDER BY department DESC;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<string>(r.rows[0][0]) == "IT";
        });

    // Test 15: GROUP BY with LIMIT.
    queryCheck(executor, "Grouped LIMIT",
        "SELECT department, COUNT(*) "
        "FROM employees GROUP BY department "
        "ORDER BY department ASC LIMIT 1;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "HR";
        });

    // Test 16: Group column must be grouped.
    rejectCheck(executor, "Reject ungrouped column",
        "SELECT name, COUNT(*) FROM employees "
        "GROUP BY department;");

    // Test 17: SUM requires numeric data.
    rejectCheck(executor, "Reject SUM(TEXT)",
        "SELECT SUM(name) FROM employees;");

    // Test 18: AVG requires numeric data.
    rejectCheck(executor, "Reject AVG(TEXT)",
        "SELECT AVG(department) FROM employees;");

    // Test 19: Only COUNT supports *.
    rejectCheck(executor, "Reject SUM(*)",
        "SELECT SUM(*) FROM employees;");

    // Test 20: COUNT over an empty table.
    runSQL(executor,
        "CREATE TABLE empty_table (id INTEGER);");

    queryCheck(executor, "COUNT empty table",
        "SELECT COUNT(*) FROM empty_table;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<int64_t>(r.rows[0][0]) == 0;
        });

    // Test 21: AVG over an empty table.
    queryCheck(executor, "AVG empty table returns NULL",
        "SELECT AVG(id) FROM empty_table;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                holds_alternative<monostate>(
                    r.rows[0][0]);
        });

    // Test 22: Fractional AVG.
    runSQL(executor,
        "INSERT INTO empty_table VALUES (1);");

    runSQL(executor,
        "INSERT INTO empty_table VALUES (2);");

    queryCheck(executor, "AVG returns fractional values",
        "SELECT AVG(id) FROM empty_table;",
        [](const auto& r) {
            return abs(get<double>(r.rows[0][0]) -
                       1.5) < 0.0001;
        });

    // Test 23: Aggregate a joined result.
    runSQL(executor,
        "CREATE TABLE departments "
        "(id INTEGER, department TEXT);");

    runSQL(executor,
        "INSERT INTO departments VALUES (1, 'IT');");

    runSQL(executor,
        "INSERT INTO departments VALUES (2, 'HR');");

    queryCheck(executor, "Aggregation after JOIN",
        "SELECT departments.department, COUNT(*) "
        "FROM departments INNER JOIN employees "
        "ON departments.department = employees.department "
        "GROUP BY departments.department;",
        [](const auto& r) {
            return r.rows.size() == 2 &&
                get<int64_t>(r.rows[0][1]) == 2 &&
                get<int64_t>(r.rows[1][1]) == 3;
        });

    // Test 24: HAVING with AVG.
    queryCheck(executor, "HAVING AVG comparison",
        "SELECT department, AVG(salary) "
        "FROM employees GROUP BY department "
        "HAVING AVG(salary) > 4500;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "IT";
        });

    // Test 25: Original SELECT still works.
    queryCheck(executor, "Basic SELECT compatibility",
        "SELECT name FROM employees "
        "WHERE salary > 5000;",
        [](const auto& r) {
            return r.rows.size() == 1 &&
                get<string>(r.rows[0][0]) == "Sara";
        });

    cout << "\n===== AGGREGATION TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
