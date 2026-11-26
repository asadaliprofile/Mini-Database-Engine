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

sql::Statement parseSQL(const string& query) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());

    return parser.parse();
}

bool rejectsSQL(const string& query) {
    try {
        (void)parseSQL(query);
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

        if (condition) ++passed;
        else ++failed;
    };

    // Test 1: Basic tokenization.
    {
        sql::Lexer lexer("SELECT * FROM students;");
        const auto tokens = lexer.tokenize();

        check(
            tokens.size() == 6 &&
            tokens[0].text == "SELECT" &&
            tokens[1].text == "*" &&
            tokens[2].text == "FROM" &&
            tokens[3].text == "students" &&
            tokens[4].text == ";" &&
            tokens[5].type == sql::TokenType::End,
            "Lexer tokenizes SELECT"
        );
    }

    // Test 2: Whitespace and comments.
    {
        sql::Lexer lexer(
            "  SELECT  *  -- comment\n"
            " FROM students;"
        );

        const auto tokens = lexer.tokenize();

        check(
            tokens.size() == 6 &&
            tokens[0].text == "SELECT" &&
            tokens[2].text == "FROM",
            "Lexer ignores whitespace and comments"
        );
    }

    // Test 3: Escaped string quotation marks.
    {
        sql::Lexer lexer("'O''Brien'");
        const auto tokens = lexer.tokenize();

        check(
            tokens.size() == 2 &&
            tokens[0].type == sql::TokenType::String &&
            tokens[0].text == "O'Brien",
            "Lexer handles escaped string quotes"
        );
    }

    // Test 4: Negative integers.
    {
        sql::Lexer lexer("-42");
        const auto tokens = lexer.tokenize();

        check(
            tokens.size() == 2 &&
            tokens[0].type == sql::TokenType::Number &&
            tokens[0].text == "-42",
            "Lexer supports negative integers"
        );
    }

    // Test 5: CREATE TABLE.
    {
        const auto statement = parseSQL(
            "CREATE TABLE students "
            "(id INTEGER, name TEXT, age INT);"
        );

        const auto& create =
            get<sql::CreateTableStatement>(statement);

        check(
            create.tableName == "students" &&
            create.columns.size() == 3 &&
            create.columns[0].name == "id" &&
            create.columns[0].type ==
                db::ColumnType::Integer &&
            create.columns[1].type ==
                db::ColumnType::Text &&
            create.columns[2].type ==
                db::ColumnType::Integer,
            "Parser recognizes CREATE TABLE"
        );
    }

    // Test 6: INSERT.
    {
        const auto statement = parseSQL(
            "INSERT INTO students VALUES "
            "(1, 'Asad', 24);"
        );

        const auto& insert =
            get<sql::InsertStatement>(statement);

        check(
            insert.tableName == "students" &&
            insert.values.size() == 3 &&
            get<int64_t>(insert.values[0]) == 1 &&
            get<string>(insert.values[1]) == "Asad" &&
            get<int64_t>(insert.values[2]) == 24,
            "Parser recognizes INSERT"
        );
    }

    // Test 7: SELECT *.
    {
        const auto statement = parseSQL(
            "SELECT * FROM students;"
        );

        const auto& select =
            get<sql::SelectStatement>(statement);

        check(
            select.tableName == "students" &&
            select.selectAll &&
            select.columns.empty() &&
            !select.where.has_value(),
            "Parser recognizes SELECT *"
        );
    }

    // Test 8: SELECT specific columns.
    {
        const auto statement = parseSQL(
            "SELECT name, age FROM students;"
        );

        const auto& select =
            get<sql::SelectStatement>(statement);

        check(
            !select.selectAll &&
            select.columns.size() == 2 &&
            select.columns[0] == "name" &&
            select.columns[1] == "age",
            "Parser recognizes column projection"
        );
    }

    // Test 9: WHERE condition.
    {
        const auto statement = parseSQL(
            "SELECT name FROM students WHERE age > 22;"
        );

        const auto& select =
            get<sql::SelectStatement>(statement);

        check(
            select.where.has_value() &&
            select.where->columnName == "age" &&
            select.where->operation ==
                sql::ComparisonOperator::Greater &&
            get<int64_t>(select.where->value) == 22,
            "Parser recognizes WHERE comparison"
        );
    }

    // Test 10: Case-insensitive SQL keywords.
    {
        const auto statement = parseSQL(
            "select * from students;"
        );

        check(
            holds_alternative<sql::SelectStatement>(
                statement
            ),
            "Parser accepts lowercase keywords"
        );
    }

    // Test 11: Not-equal operator.
    {
        const auto statement = parseSQL(
            "SELECT * FROM students WHERE age <> 20;"
        );

        const auto& select =
            get<sql::SelectStatement>(statement);

        check(
            select.where->operation ==
                sql::ComparisonOperator::NotEqual,
            "Parser supports SQL not-equal operator"
        );
    }

    // Test 12: String comparison.
    {
        const auto statement = parseSQL(
            "SELECT * FROM students "
            "WHERE name = 'Asad';"
        );

        const auto& select =
            get<sql::SelectStatement>(statement);

        check(
            select.where.has_value() &&
            get<string>(select.where->value) == "Asad",
            "Parser supports string comparisons"
        );
    }

    // Test 13: Semicolon is optional.
    check(
        holds_alternative<sql::SelectStatement>(
            parseSQL("SELECT * FROM students")
        ),
        "Parser accepts optional semicolon"
    );

    // Test 14: Reject malformed CREATE TABLE.
    check(
        rejectsSQL(
            "CREATE TABLE students id INTEGER);"
        ),
        "Reject missing opening parenthesis"
    );

    // Test 15: Reject malformed INSERT.
    check(
        rejectsSQL(
            "INSERT INTO students (1, 'Asad');"
        ),
        "Reject INSERT without VALUES"
    );

    // Test 16: Reject malformed SELECT.
    check(
        rejectsSQL(
            "SELECT name students;"
        ),
        "Reject SELECT without FROM"
    );

    // Test 17: Reject unsupported SQL.
    check(
        rejectsSQL("DROP TABLE students;"),
        "Reject unsupported SQL command"
    );

    // Test 18: Reject unterminated string.
    check(
        rejectsSQL(
            "INSERT INTO students VALUES (1, 'Asad);"
        ),
        "Reject unterminated SQL string"
    );

    // Test 19: Reject invalid characters.
    check(
        rejectsSQL("SELECT @ FROM students;"),
        "Reject invalid SQL characters"
    );

    // Test 20: Reject multiple statements.
    check(
        rejectsSQL(
            "SELECT * FROM students; "
            "SELECT * FROM students;"
        ),
        "Reject unexpected extra statement"
    );

    // Test 21: Reject integer overflow.
    check(
        rejectsSQL(
            "INSERT INTO students VALUES "
            "(999999999999999999999999999);"
        ),
        "Reject out-of-range integers"
    );

    // Test 22: Reject incomplete WHERE.
    check(
        rejectsSQL(
            "SELECT * FROM students WHERE age >;"
        ),
        "Reject incomplete WHERE condition"
    );

    // Test 23: Reject reserved identifiers.
    check(
        rejectsSQL(
            "CREATE TABLE SELECT (id INTEGER);"
        ),
        "Reject reserved SQL identifiers"
    );

    // Test 24: Reject missing column type.
    check(
        rejectsSQL(
            "CREATE TABLE students (id);"
        ),
        "Reject missing column type"
    );

    cout << "\n===== SQL PARSER TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}
