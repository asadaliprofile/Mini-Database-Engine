#ifndef SQL_AST_H
#define SQL_AST_H

#include "db/Value.h"

#include <cstddef>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace sql {

struct CreateTableStatement {
    std::string tableName;
    std::vector<db::Column> columns;
};

struct InsertStatement {
    std::string tableName;
    std::vector<db::Value> values;
};

enum class ComparisonOperator {
    Equal,
    NotEqual,
    Less,
    LessEqual,
    Greater,
    GreaterEqual
};

struct Condition {
    std::string columnName;
    ComparisonOperator operation;
    db::Value value;
};


enum class FilterOperator {
    Comparison,
    And,
    Or
};

// One instruction in a postfix boolean expression.
struct FilterTerm {
    FilterOperator operation;

    // Present only when operation == Comparison.
    std::optional<Condition> comparison;
};

struct OrderByClause {
    std::string columnName;
    bool descending = false;
};


enum class JoinType {
    Inner,
    Left
};

struct JoinClause {
    JoinType type;

    std::string rightTable;

    // Equality join:
    // students.course_id = courses.id
    std::string leftColumn;
    std::string rightColumn;
};


enum class AggregateFunction {
    Count,
    Sum,
    Avg,
    Min,
    Max
};

struct AggregateExpression {
    AggregateFunction function;
    std::string columnName;
    bool countAll = false;
};

struct SelectItem {
    // Exactly one of these is used.
    std::optional<std::string> column;
    std::optional<AggregateExpression> aggregate;
};

struct HavingClause {
    AggregateExpression aggregate;
    ComparisonOperator operation;
    db::Value value;
};

struct SelectStatement {
    std::string tableName;

    bool selectAll = false;
    bool distinct = false;

    // Preserved for existing SELECT and JOIN code.
    std::vector<std::string> columns;

    // Structured SELECT expressions.
    std::vector<SelectItem> items;

    std::optional<Condition> where;
    std::vector<FilterTerm> filter;

    std::optional<OrderByClause> orderBy;
    std::optional<std::size_t> limit;
    std::optional<JoinClause> join;

    // Aggregation options.
    std::optional<std::string> groupBy;
    std::optional<HavingClause> having;
};

struct UpdateStatement {
    std::string tableName;

    // Supports one SET assignment per UPDATE statement.
    std::string columnName;
    db::Value newValue;

    // WHERE is optional.
    std::optional<Condition> where;
};

struct DeleteStatement {
    std::string tableName;

    // Without WHERE, delete all rows.
    std::optional<Condition> where;
};

using Statement = std::variant<
    CreateTableStatement,
    InsertStatement,
    SelectStatement,
    UpdateStatement,
    DeleteStatement
>;

}
#endif
