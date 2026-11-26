#include "engine/QueryPlanner.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace engine {

namespace {

std::optional<std::size_t> findColumn(
    const db::Table& table,
    const std::string& name
) {
    const auto& columns = table.columns();

    for (std::size_t i = 0;
         i < columns.size();
         ++i) {

        if (columns[i].name == name) {
            return i;
        }
    }

    return std::nullopt;
}

std::string operationName(
    sql::ComparisonOperator operation
) {
    using Op = sql::ComparisonOperator;

    switch (operation) {
        case Op::Equal:
            return "=";
        case Op::NotEqual:
            return "!=";
        case Op::Less:
            return "<";
        case Op::LessEqual:
            return "<=";
        case Op::Greater:
            return ">";
        case Op::GreaterEqual:
            return ">=";
    }

    return "?";
}

std::optional<QueryPlan> indexedCondition(
    const db::Table& table,
    const sql::Condition& condition
) {
    const auto columnIndex =
        findColumn(table, condition.columnName);

    if (!columnIndex ||
        !table.hasIndex(condition.columnName)) {
        return std::nullopt;
    }

    const auto& column = table.columns()[*columnIndex];
    const auto& value = condition.value;

    // Index keys must match the stored column type.
    const bool isInteger =
        column.type == db::ColumnType::Integer &&
        std::holds_alternative<std::int64_t>(value);

    const bool isText =
        column.type == db::ColumnType::Text &&
        std::holds_alternative<std::string>(value);

    if (!isInteger && !isText) {
        return std::nullopt;
    }

    using Op = sql::ComparisonOperator;

    QueryPlan plan;
    plan.description =
        " on " + condition.columnName + " " +
        operationName(condition.operation);

    if (condition.operation == Op::Equal) {
        const auto positions = table.indexedLookup(
            condition.columnName, value
        );

        if (!positions) {
            return std::nullopt;
        }

        plan.accessPath = AccessPath::IndexLookup;
        plan.description =
            "INDEX LOOKUP" + plan.description;
        plan.rowPositions = *positions;
    }
    else if (isInteger &&
             condition.operation != Op::NotEqual) {

        // The B+ tree range method is inclusive.
        // We'll recheck strict < and > predicates
        // in the normal WHERE evaluator.
        const db::Value smallest =
            std::numeric_limits<std::int64_t>::min();

        const db::Value largest =
            std::numeric_limits<std::int64_t>::max();

        const bool lowerBound =
            condition.operation == Op::Greater ||
            condition.operation == Op::GreaterEqual;

        const db::Value minimum =
            lowerBound ? value : smallest;

        const db::Value maximum =
            lowerBound ? largest : value;

        const auto positions = table.indexedRange(
            condition.columnName,
            minimum,
            maximum
        );

        if (!positions) {
            return std::nullopt;
        }

        plan.accessPath = AccessPath::IndexRange;
        plan.description =
            "INDEX RANGE" + plan.description;
        plan.rowPositions = *positions;
    }
    else {
        // TEXT equality is supported. TEXT range
        // planning can be added independently.
        return std::nullopt;
    }

    // The B+ tree returns positions in key order.
    // Restore table order to preserve SELECT behavior.
    std::sort(
        plan.rowPositions.begin(),
        plan.rowPositions.end()
    );

    plan.rowPositions.erase(
        std::unique(
            plan.rowPositions.begin(),
            plan.rowPositions.end()
        ),
        plan.rowPositions.end()
    );

    return plan;
}

} // namespace

QueryPlan QueryPlanner::choose(
    const db::Table& table,
    const sql::SelectStatement& statement
) {
    QueryPlan scan;
    scan.description =
        "TABLE SCAN on " + table.name();

    // A JOIN is planned separately by the
    // relational execution path.
    if (statement.join) {
        return scan;
    }

    std::vector<sql::Condition> comparisons;

    if (!statement.filter.empty()) {
        for (const auto& term : statement.filter) {
            if (term.operation ==
                    sql::FilterOperator::Or) {

                // A single indexed conjunct is not
                // sufficient to cover an OR expression.
                return scan;
            }

            if (term.operation ==
                    sql::FilterOperator::Comparison &&
                term.comparison) {

                comparisons.push_back(*term.comparison);
            }
        }
    }
    else if (statement.where) {
        comparisons.push_back(*statement.where);
    }

    std::optional<QueryPlan> best;

    for (const auto& comparison : comparisons) {
        auto candidate = indexedCondition(
            table, comparison
        );

        if (!candidate) {
            continue;
        }

        // A simple selectivity heuristic:
        // choose the index returning the fewest rows.
        if (!best ||
            candidate->rowPositions.size() <
                best->rowPositions.size()) {

            best = std::move(candidate);
        }
    }

    if (!best) {
        return scan;
    }

    // A scan is preferable when the index does
    // not narrow down the candidate set.
    if (best->rowPositions.size() >= table.rowCount()) {
        return scan;
    }

    best->description +=
        " (" +
        std::to_string(best->rowPositions.size()) +
        " candidate rows)";

    return *best;
}

std::string QueryPlanner::explain(
    const db::Database& database,
    const sql::SelectStatement& statement
) {
    std::string explanation;

    if (statement.join) {
        // Validate that both tables exist.
        (void)database.getTable(statement.tableName);
        (void)database.getTable(
            statement.join->rightTable
        );

        explanation =
            "HASH JOIN: " + statement.tableName +
            " with " + statement.join->rightTable;

        if (statement.join->type == sql::JoinType::Left) {
            explanation += " (LEFT)";
        }
        else {
            explanation += " (INNER)";
        }

        explanation +=
            "\nAccess path: in-memory hash table "
            "over the right-hand join key";
    }
    else {
        const auto& table =
            database.getTable(statement.tableName);

        const QueryPlan plan = choose(table, statement);

        explanation = plan.description;
    }

    bool hasAggregate =
        statement.groupBy.has_value() ||
        statement.having.has_value();

    for (const auto& item : statement.items) {
        if (item.aggregate) {
            hasAggregate = true;
        }
    }

    if (hasAggregate) {
        explanation += "\nAggregation: enabled";
    }

    if (statement.orderBy) {
        explanation += "\nSorting: ORDER BY";
    }

    if (statement.distinct) {
        explanation += "\nDeduplication: DISTINCT";
    }

    if (statement.limit) {
        explanation +=
            "\nOutput limit: " +
            std::to_string(*statement.limit);
    }

    return explanation;
}

} // namespace engine
