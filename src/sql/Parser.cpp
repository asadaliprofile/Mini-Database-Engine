#include "sql/Parser.h"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace sql {

namespace {

std::string uppercase(std::string value) {
    std::transform(
        value.begin(),
        value.end(),
        value.begin(),
        [](unsigned char c) {
            return static_cast<char>(std::toupper(c));
        }
    );

    return value;
}

bool isReservedKeyword(const std::string& name) {
    static const std::unordered_set<std::string>
        reserved = {
            "CREATE", "TABLE", "INSERT", "INTO",
            "VALUES", "SELECT", "FROM", "WHERE",
            "INTEGER", "INT", "TEXT",
            "UPDATE", "DELETE", "SET",
            "JOIN", "INNER", "LEFT", "RIGHT",
            "ON", "GROUP", "BY", "HAVING",
            "ORDER", "LIMIT", "DISTINCT",
            "AND", "OR", "NOT", "NULL",
            "PRIMARY", "KEY", "UNIQUE",
            "BEGIN", "COMMIT", "ROLLBACK",
            "ORDER", "BY", "ASC", "DESC", "LIMIT", "DISTINCT",
            "JOIN", "INNER", "LEFT", "OUTER", "ON",
            "COUNT", "SUM", "AVG", "MIN", "MAX",
        };

    return reserved.count(uppercase(name)) != 0;
}

} // namespace

Parser::Parser(std::vector<Token> tokens)
    : tokens_(std::move(tokens)) {

    if (tokens_.empty() ||
        tokens_.back().type != TokenType::End) {
        throw std::invalid_argument(
            "Parser requires an end token."
        );
    }
}

const Token& Parser::current() const {
    return tokens_.at(position_);
}

[[noreturn]] void Parser::error(
    const std::string& message
) const {
    throw std::runtime_error(
        "SQL syntax error at position " +
        std::to_string(current().position) +
        ": " + message
    );
}

bool Parser::matchKeyword(
    const std::string& keyword
) {
    if (current().type == TokenType::Identifier &&
        uppercase(current().text) == keyword) {

        ++position_;
        return true;
    }

    return false;
}

bool Parser::matchSymbol(
    const std::string& symbol
) {
    if (current().type == TokenType::Symbol &&
        current().text == symbol) {

        ++position_;
        return true;
    }

    return false;
}

void Parser::expectKeyword(
    const std::string& keyword
) {
    if (!matchKeyword(keyword)) {
        error("Expected keyword " + keyword);
    }
}

void Parser::expectSymbol(
    const std::string& symbol
) {
    if (!matchSymbol(symbol)) {
        error("Expected symbol " + symbol);
    }
}

std::string Parser::expectIdentifier() {
    if (current().type != TokenType::Identifier) {
        error("Expected an identifier.");
    }

    if (isReservedKeyword(current().text)) {
        error(
            "Reserved keyword cannot be used as an "
            "unquoted identifier: " + current().text
        );
    }

    const std::string name = current().text;
    ++position_;

    return name;
}


std::string Parser::parseColumnReference() {
    std::string name = expectIdentifier();

    if (matchSymbol(".")) {
        name += ".";
        name += expectIdentifier();
    }

    return name;
}


bool Parser::isAggregateFunction() const {
    if (current().type != TokenType::Identifier) {
        return false;
    }

    const std::string name = uppercase(current().text);

    return name == "COUNT" ||
           name == "SUM" ||
           name == "AVG" ||
           name == "MIN" ||
           name == "MAX";
}

AggregateExpression Parser::parseAggregateExpression() {
    if (!isAggregateFunction()) {
        error("Expected aggregate function.");
    }

    const std::string name = uppercase(current().text);
    ++position_;

    AggregateExpression aggregate;

    if (name == "COUNT") {
        aggregate.function = AggregateFunction::Count;
    }
    else if (name == "SUM") {
        aggregate.function = AggregateFunction::Sum;
    }
    else if (name == "AVG") {
        aggregate.function = AggregateFunction::Avg;
    }
    else if (name == "MIN") {
        aggregate.function = AggregateFunction::Min;
    }
    else {
        aggregate.function = AggregateFunction::Max;
    }

    expectSymbol("(");

    if (matchSymbol("*")) {
        if (aggregate.function != AggregateFunction::Count) {
            error("Only COUNT supports the * argument.");
        }

        aggregate.countAll = true;
    }
    else {
        aggregate.columnName = parseColumnReference();
    }

    expectSymbol(")");

    return aggregate;
}

SelectItem Parser::parseSelectItem() {
    SelectItem item;

    if (isAggregateFunction()) {
        item.aggregate = parseAggregateExpression();
    }
    else {
        item.column = parseColumnReference();
    }

    return item;
}

JoinClause Parser::parseJoinClause() {
    JoinClause join;

    if (matchKeyword("INNER")) {
        expectKeyword("JOIN");
        join.type = JoinType::Inner;
    }
    else if (matchKeyword("LEFT")) {
        // Optional OUTER keyword.
        matchKeyword("OUTER");
        expectKeyword("JOIN");
        join.type = JoinType::Left;
    }
    else {
        expectKeyword("JOIN");
        join.type = JoinType::Inner;
    }

    join.rightTable = expectIdentifier();

    expectKeyword("ON");

    join.leftColumn = parseColumnReference();

    expectSymbol("=");

    join.rightColumn = parseColumnReference();

    return join;
}

db::Value Parser::parseValue() {

    // SQL NULL literal.
    if (matchKeyword("NULL")) {
        return std::monostate{};
    }

    if (current().type == TokenType::String) {
        const std::string value = current().text;
        ++position_;

        return value;
    }

    if (current().type == TokenType::Number) {
        const std::string text = current().text;
        std::int64_t number = 0;

        const char* begin = text.data();
        const char* end = begin + text.size();

        const auto result =
            std::from_chars(begin, end, number);

        if (result.ec != std::errc{} ||
            result.ptr != end) {
            error("Invalid or out-of-range integer.");
        }

        ++position_;
        return number;
    }

    error("Expected INTEGER or TEXT literal.");
}

ComparisonOperator Parser::parseComparisonOperator() {
    if (matchSymbol("=")) {
        return ComparisonOperator::Equal;
    }

    if (matchSymbol("!=") || matchSymbol("<>")) {
        return ComparisonOperator::NotEqual;
    }

    if (matchSymbol("<=")) {
        return ComparisonOperator::LessEqual;
    }

    if (matchSymbol(">=")) {
        return ComparisonOperator::GreaterEqual;
    }

    if (matchSymbol("<")) {
        return ComparisonOperator::Less;
    }

    if (matchSymbol(">")) {
        return ComparisonOperator::Greater;
    }

    error("Expected a comparison operator.");
}

CreateTableStatement Parser::parseCreateTable() {
    expectKeyword("TABLE");

    CreateTableStatement statement;
    statement.tableName = expectIdentifier();

    expectSymbol("(");

    do {
        db::Column column;
        column.name = expectIdentifier();

        if (matchKeyword("INTEGER") ||
            matchKeyword("INT")) {

            column.type = db::ColumnType::Integer;
        }
        else if (matchKeyword("TEXT")) {
            column.type = db::ColumnType::Text;
        }
        else {
            error("Expected INTEGER or TEXT column type.");
        }

        // Parse optional column constraints.
        while (true) {
            if (matchKeyword("PRIMARY")) {
                if (column.primaryKey) {
                    error("Duplicate PRIMARY KEY constraint.");
                }

                expectKeyword("KEY");
                column.primaryKey = true;
            }
            else if (matchKeyword("UNIQUE")) {
                if (column.unique) {
                    error("Duplicate UNIQUE constraint.");
                }

                column.unique = true;
            }
            else if (matchKeyword("NOT")) {
                expectKeyword("NULL");

                if (column.notNull) {
                    error("Duplicate NOT NULL constraint.");
                }

                column.notNull = true;
            }
            else {
                break;
            }
        }

        statement.columns.push_back(
            std::move(column)
        );

    } while (matchSymbol(","));

    expectSymbol(")");

    return statement;
}

InsertStatement Parser::parseInsert() {
    expectKeyword("INTO");

    InsertStatement statement;
    statement.tableName = expectIdentifier();

    expectKeyword("VALUES");
    expectSymbol("(");

    statement.values.push_back(parseValue());

    while (matchSymbol(",")) {
        statement.values.push_back(parseValue());
    }

    expectSymbol(")");

    return statement;
}


Condition Parser::parseCondition() {
    Condition condition;

    condition.columnName = parseColumnReference();
    condition.operation = parseComparisonOperator();
    condition.value = parseValue();

    return condition;
}


std::vector<FilterTerm>
Parser::parseBooleanPrimary() {
    // Parentheses override normal precedence.
    if (matchSymbol("(")) {
        auto expression = parseBooleanOr();
        expectSymbol(")");
        return expression;
    }

    // A simple comparison such as age > 20.
    Condition condition = parseCondition();

    return {
        {
            FilterOperator::Comparison,
            std::move(condition)
        }
    };
}

std::vector<FilterTerm>
Parser::parseBooleanAnd() {
    auto expression = parseBooleanPrimary();

    while (matchKeyword("AND")) {
        auto right = parseBooleanPrimary();

        // Append the right-hand expression,
        // followed by the AND instruction.
        expression.insert(
            expression.end(),
            right.begin(),
            right.end()
        );

        expression.push_back({
            FilterOperator::And,
            std::nullopt
        });
    }

    return expression;
}

std::vector<FilterTerm>
Parser::parseBooleanOr() {
    auto expression = parseBooleanAnd();

    while (matchKeyword("OR")) {
        auto right = parseBooleanAnd();

        expression.insert(
            expression.end(),
            right.begin(),
            right.end()
        );

        expression.push_back({
            FilterOperator::Or,
            std::nullopt
        });
    }

    return expression;
}

SelectStatement Parser::parseSelect() {
    SelectStatement statement;

    statement.distinct = matchKeyword("DISTINCT");

    if (matchSymbol("*")) {
        statement.selectAll = true;
    }
    else {
        auto addItem = [&]() {
            SelectItem item = parseSelectItem();

            if (item.column) {
                statement.columns.push_back(*item.column);
            }

            statement.items.push_back(std::move(item));
        };

        addItem();

        while (matchSymbol(",")) {
            addItem();
        }
    }

    expectKeyword("FROM");
    statement.tableName = expectIdentifier();

    // Optional JOIN between two tables.
    if (current().type == TokenType::Identifier) {
        const std::string keyword =
            uppercase(current().text);

        if (keyword == "JOIN" ||
            keyword == "INNER" ||
            keyword == "LEFT") {

            statement.join = parseJoinClause();
        }
    }

    if (matchKeyword("WHERE")) {
        statement.filter = parseBooleanOr();

        if (statement.filter.size() == 1 &&
            statement.filter[0].operation ==
                FilterOperator::Comparison) {

            statement.where =
                statement.filter[0].comparison;
        }
    }

    // GROUP BY follows WHERE.
    if (matchKeyword("GROUP")) {
        expectKeyword("BY");
        statement.groupBy = parseColumnReference();
    }

    // HAVING filters aggregated groups.
    if (matchKeyword("HAVING")) {
        HavingClause having;

        having.aggregate = parseAggregateExpression();
        having.operation = parseComparisonOperator();
        having.value = parseValue();

        statement.having = std::move(having);
    }

    if (matchKeyword("ORDER")) {
        expectKeyword("BY");

        OrderByClause order;
        order.columnName = parseColumnReference();

        if (matchKeyword("DESC")) {
            order.descending = true;
        }
        else {
            matchKeyword("ASC");
        }

        statement.orderBy = std::move(order);
    }

    if (matchKeyword("LIMIT")) {
        if (current().type != TokenType::Number) {
            error("Expected nonnegative LIMIT value.");
        }

        const std::string text = current().text;

        if (text.empty() || text[0] == '-') {
            error("LIMIT cannot be negative.");
        }

        std::size_t number = 0;

        const char* begin = text.data();
        const char* end = begin + text.size();

        const auto parsed =
            std::from_chars(begin, end, number);

        if (parsed.ec != std::errc{} ||
            parsed.ptr != end) {

            error("Invalid or out-of-range LIMIT.");
        }

        statement.limit = number;
        ++position_;
    }

    return statement;
}

UpdateStatement Parser::parseUpdate() {
    UpdateStatement statement;

    // UPDATE table_name
    statement.tableName = expectIdentifier();

    // SET column = value
    expectKeyword("SET");

    statement.columnName = expectIdentifier();

    expectSymbol("=");

    statement.newValue = parseValue();

    // Optional WHERE clause.
    if (matchKeyword("WHERE")) {
        statement.where = parseCondition();
    }

    return statement;
}

DeleteStatement Parser::parseDelete() {
    DeleteStatement statement;

    // DELETE FROM table_name
    expectKeyword("FROM");

    statement.tableName = expectIdentifier();

    // Optional WHERE clause.
    if (matchKeyword("WHERE")) {
        statement.where = parseCondition();
    }

    return statement;
}


Statement Parser::parse() {
    Statement statement;

    if (matchKeyword("CREATE")) {
        statement = parseCreateTable();
    }
    else if (matchKeyword("INSERT")) {
        statement = parseInsert();
    }
    else if (matchKeyword("SELECT")) {
        statement = parseSelect();
    }
    else if (matchKeyword("UPDATE")) {
        statement = parseUpdate();
    }
    else if (matchKeyword("DELETE")) {
        statement = parseDelete();
    }
    else {
        error("Unsupported SQL statement.");
    }

    // Optional trailing semicolon.
    matchSymbol(";");

    if (current().type != TokenType::End) {
        error("Unexpected tokens after statement.");
    }

    return statement;
}


} // namespace sql
