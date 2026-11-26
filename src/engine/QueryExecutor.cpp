#include "engine/QueryExecutor.h"
#include "engine/QueryPlanner.h"

#include <cstddef>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <algorithm>
#include <set>
#include <functional>

#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>
#include <unordered_map>


namespace engine {

namespace {

std::size_t findColumnIndex(
    const db::Table& table,
    const std::string& columnName
) {
    const auto& columns = table.columns();

    for (std::size_t i = 0; i < columns.size(); ++i) {
        if (columns[i].name == columnName) {
            return i;
        }
    }

    throw std::invalid_argument(
        "Unknown column: " + columnName
    );
}

void validateValueType(
    db::ColumnType type,
    const db::Value& value
) {
    // NULL is a valid SQL literal.
    // Table constraints determine whether storage
    // of NULL is permitted.
    if (std::holds_alternative<std::monostate>(
            value)) {
        return;
    }

    const bool validInteger =
        type == db::ColumnType::Integer &&
        std::holds_alternative<std::int64_t>(value);

    const bool validText =
        type == db::ColumnType::Text &&
        std::holds_alternative<std::string>(value);

    if (!validInteger && !validText) {
        throw std::invalid_argument(
            "Column type does not match SQL value."
        );
    }
}

template <typename T>
bool compareTyped(
    const T& left,
    const T& right,
    sql::ComparisonOperator operation
) {
    switch (operation) {
        case sql::ComparisonOperator::Equal:
            return left == right;

        case sql::ComparisonOperator::NotEqual:
            return left != right;

        case sql::ComparisonOperator::Less:
            return left < right;

        case sql::ComparisonOperator::LessEqual:
            return left <= right;

        case sql::ComparisonOperator::Greater:
            return left > right;

        case sql::ComparisonOperator::GreaterEqual:
            return left >= right;
    }

    throw std::invalid_argument(
        "Unsupported comparison operator."
    );
}

bool compareValues(
    const db::Value& left,
    const db::Value& right,
    sql::ComparisonOperator operation
) {
    if (std::holds_alternative<std::monostate>(left) ||
        std::holds_alternative<std::monostate>(right)) {
        return false;
    }

    if (const auto* number =
            std::get_if<std::int64_t>(&left)) {

        if (const auto* other =
                std::get_if<std::int64_t>(&right)) {
            return compareTyped(*number, *other, operation);
        }

        if (const auto* other =
                std::get_if<double>(&right)) {
            return compareTyped(
                static_cast<double>(*number),
                *other,
                operation
            );
        }
    }

    if (const auto* number = std::get_if<double>(&left)) {
        if (const auto* other =
                std::get_if<double>(&right)) {
            return compareTyped(*number, *other, operation);
        }

        if (const auto* other =
                std::get_if<std::int64_t>(&right)) {
            return compareTyped(
                *number,
                static_cast<double>(*other),
                operation
            );
        }
    }

    if (const auto* text =
            std::get_if<std::string>(&left)) {

        if (const auto* other =
                std::get_if<std::string>(&right)) {
            return compareTyped(*text, *other, operation);
        }
    }

    throw std::invalid_argument(
        "Incompatible values in comparison."
    );
}

// Resolve a WHERE column once, and validate
// the literal type before scanning any rows.
std::optional<std::size_t> resolveCondition(
    const db::Table& table,
    const std::optional<sql::Condition>& condition
) {
    if (!condition) {
        return std::nullopt;
    }

    const std::size_t index =
        findColumnIndex(table, condition->columnName);

    validateValueType(
        table.columns()[index].type,
        condition->value
    );

    return index;
}

bool matchesCondition(
    const db::Row& row,
    const std::optional<sql::Condition>& condition,
    const std::optional<std::size_t>& conditionIndex
) {
    if (!condition) {
        return true;
    }

    return compareValues(
        row[*conditionIndex],
        condition->value,
        condition->operation
    );
}


std::size_t resolveJoinedColumn(
    const db::Table& table,
    const std::string& reference
) {
    const auto& columns = table.columns();

    std::optional<std::size_t> match;

    for (std::size_t i = 0; i < columns.size(); ++i) {
        const std::string& fullName = columns[i].name;

        // Fully qualified references match exactly.
        if (reference.find('.') != std::string::npos) {
            if (fullName == reference) {
                return i;
            }
            continue;
        }

        // Unqualified names match the suffix
        // following the last dot.
        const std::size_t dot = fullName.rfind('.');

        const std::string shortName =
            dot == std::string::npos
                ? fullName
                : fullName.substr(dot + 1);

        if (shortName == reference) {
            if (match) {
                throw std::invalid_argument(
                    "Ambiguous column: " + reference
                );
            }

            match = i;
        }
    }

    if (!match) {
        throw std::invalid_argument(
            "Unknown column: " + reference
        );
    }

    return *match;
}


} // namespace

QueryExecutor::QueryExecutor(
    db::Database& database
)
    : database_(database) {}

QueryResult QueryExecutor::execute(
    const sql::Statement& statement
) {
    return std::visit(
        [this](const auto& command) -> QueryResult {
            using T = std::decay_t<decltype(command)>;

            if constexpr (
                std::is_same_v<
                    T, sql::CreateTableStatement
                >
            ) {
                return executeCreate(command);
            }
            else if constexpr (
                std::is_same_v<
                    T, sql::InsertStatement
                >
            ) {
                return executeInsert(command);
            }
            else if constexpr (
                std::is_same_v<
                    T, sql::SelectStatement
                >
            ) {
                return executeSelect(command);
            }
            else if constexpr (
                std::is_same_v<
                    T, sql::UpdateStatement
                >
            ) {
                return executeUpdate(command);
            }
            else if constexpr (
                std::is_same_v<
                    T, sql::DeleteStatement
                >
            ) {
                return executeDelete(command);
            }
        },
        statement
    );
}

QueryResult QueryExecutor::executeCreate(
    const sql::CreateTableStatement& statement
) {
    database_.createTable(
        statement.tableName,
        statement.columns
    );

    QueryResult result;
    result.message = "Table created successfully.";
    return result;
}

QueryResult QueryExecutor::executeInsert(
    const sql::InsertStatement& statement
) {
    db::Table& table =
        database_.getTable(statement.tableName);

    table.insert(statement.values);

    QueryResult result;
    result.affectedRows = 1;
    result.message = "1 row inserted.";
    return result;
}


QueryResult QueryExecutor::executeSelect(
    const sql::SelectStatement& statement
) {


    // Execute a JOIN between two tables.
    if (statement.join) {
        const auto& join = *statement.join;

        if (statement.tableName == join.rightTable) {
            throw std::invalid_argument(
                "Self-joins require table aliases, "
                "which are not supported yet."
            );
        }

        const db::Table& left =
            database_.getTable(statement.tableName);

        const db::Table& right =
            database_.getTable(join.rightTable);

        // Build a temporary schema with
        // fully qualified column names.
        std::vector<db::Column> joinedColumns;

        for (const auto& column : left.columns()) {
            joinedColumns.push_back({
                left.name() + "." + column.name,
                column.type
            });
        }

        for (const auto& column : right.columns()) {
            joinedColumns.push_back({
                right.name() + "." + column.name,
                column.type
            });
        }

        db::Table joined(
            "__join_result",
            std::move(joinedColumns)
        );

        // Resolve both sides of the ON equality.
        const std::size_t firstIndex =
            resolveJoinedColumn(
                joined, join.leftColumn
            );

        const std::size_t secondIndex =
            resolveJoinedColumn(
                joined, join.rightColumn
            );

        const std::size_t leftWidth =
            left.columns().size();

        // The ON clause must connect one column
        // from each table, in either orientation.
        const bool firstIsLeft =
            firstIndex < leftWidth;

        const bool secondIsLeft =
            secondIndex < leftWidth;

        if (firstIsLeft == secondIsLeft) {
            throw std::invalid_argument(
                "JOIN ON must compare one column "
                "from each table."
            );
        }

        const std::size_t leftKey =
            firstIsLeft ? firstIndex : secondIndex;

        const std::size_t rightKey =
            firstIsLeft
                ? secondIndex - leftWidth
                : firstIndex - leftWidth;

        if (left.columns()[leftKey].type !=
            right.columns()[rightKey].type) {

            throw std::invalid_argument(
                "JOIN key column types do not match."
            );
        }

        // Nested-loop join.
        
        // Build a hash table using the right table's
        // join keys. Each key may match multiple rows.
        std::unordered_map<
            db::Value,
            std::vector<const db::Row*>
        > rightByKey;

        for (const auto& rightRow : right.rows()) {
            const db::Value& key = rightRow[rightKey];

            if (std::holds_alternative<std::monostate>(
                    key)) {
                continue;
            }

            rightByKey[key].push_back(&rightRow);
        }

        // Probe the hash table for each left row.
        for (const auto& leftRow : left.rows()) {
            const db::Value& key = leftRow[leftKey];

            const auto match =
                std::holds_alternative<std::monostate>(
                    key
                )
                    ? rightByKey.end()
                    : rightByKey.find(key);

            if (match != rightByKey.end()) {
                for (const db::Row* rightRow :
                     match->second) {

                    db::Row combined = leftRow;

                    combined.insert(
                        combined.end(),
                        rightRow->begin(),
                        rightRow->end()
                    );

                    joined.insert(std::move(combined));
                }
            }
            else if (join.type == sql::JoinType::Left) {
                // Preserve unmatched left rows.
                db::Row combined = leftRow;

                combined.insert(
                    combined.end(),
                    right.columns().size(),
                    std::monostate{}
                );

                joined.insert(std::move(combined));
            }
        }

        // Convert the JOIN result into a temporary
        // table, then reuse the existing SELECT engine.
        db::Database temporaryDatabase;

        temporaryDatabase.createTable(
            "__joined",
            joined.columns()
        );

        auto& temporaryTable =
            temporaryDatabase.getTable("__joined");

        for (const auto& row : joined.rows()) {
            temporaryTable.insert(row);
        }

        sql::SelectStatement rewritten = statement;

        rewritten.tableName = "__joined";
        rewritten.join.reset();

        // Resolve the projection.
        if (!rewritten.selectAll) {
            for (auto& column : rewritten.columns) {
                column = joined.columns()[
                    resolveJoinedColumn(joined, column)
                ].name;
            }
        }

        // Resolve WHERE column references.
        if (rewritten.where) {
            rewritten.where->columnName =
                joined.columns()[
                    resolveJoinedColumn(
                        joined,
                        rewritten.where->columnName
                    )
                ].name;
        }

        for (auto& term : rewritten.filter) {
            if (term.comparison) {
                term.comparison->columnName =
                    joined.columns()[
                        resolveJoinedColumn(
                            joined,
                            term.comparison->columnName
                        )
                    ].name;
            }
        }

        // Resolve ORDER BY, including columns
        // that were not projected.
        if (rewritten.orderBy) {
            rewritten.orderBy->columnName =
                joined.columns()[
                    resolveJoinedColumn(
                        joined,
                        rewritten.orderBy->columnName
                    )
                ].name;
        }


        // Resolve columns used by aggregate expressions.
        for (auto& item : rewritten.items) {
            if (item.column) {
                item.column = joined.columns()[
                    resolveJoinedColumn(joined, *item.column)
                ].name;
            }

            if (item.aggregate &&
                !item.aggregate->countAll) {

                item.aggregate->columnName =
                    joined.columns()[
                        resolveJoinedColumn(
                            joined,
                            item.aggregate->columnName
                        )
                    ].name;
            }
        }

        if (rewritten.groupBy) {
            rewritten.groupBy = joined.columns()[
                resolveJoinedColumn(
                    joined,
                    *rewritten.groupBy
                )
            ].name;
        }

        if (rewritten.having &&
            !rewritten.having->aggregate.countAll) {

            auto& column =
                rewritten.having->aggregate.columnName;

            column = joined.columns()[
                resolveJoinedColumn(joined, column)
            ].name;
        }

        QueryExecutor temporaryExecutor(
            temporaryDatabase
        );

        return temporaryExecutor.execute(rewritten);
    }


    // Route grouping and aggregate queries to
    // the aggregate execution path.
    bool hasAggregate = false;

    for (const auto& item : statement.items) {
        if (item.aggregate) {
            hasAggregate = true;
            break;
        }
    }

    if (hasAggregate ||
        statement.groupBy ||
        statement.having) {

        return executeAggregateSelect(statement);
    }


    const db::Table& table =
        database_.getTable(statement.tableName);
    
    const QueryPlan plan =
        QueryPlanner::choose(table, statement);

    std::vector<const db::Row*> candidateRows;

    if (plan.accessPath == AccessPath::TableScan) {
        for (const auto& row : table.rows()) {
            candidateRows.push_back(&row);
        }
    }
    else {
        for (std::size_t position : plan.rowPositions) {
            candidateRows.push_back(
                &table.rows().at(position)
            );
        }
    }

    QueryResult result;
    std::vector<std::size_t> selectedIndices;

    // 1. Resolve requested SELECT columns.
    if (statement.selectAll) {
        for (std::size_t i = 0;
             i < table.columns().size();
             ++i) {

            selectedIndices.push_back(i);
            result.columnNames.push_back(
                table.columns()[i].name
            );
        }
    }
    else {
        if (statement.columns.empty()) {
            throw std::invalid_argument(
                "SELECT requires at least one column."
            );
        }

        for (const auto& column :
             statement.columns) {

            const std::size_t index =
                findColumnIndex(table, column);

            selectedIndices.push_back(index);
            result.columnNames.push_back(
                table.columns()[index].name
            );
        }
    }

    // 2. Resolve ORDER BY before executing,
    // including when the table has no rows.
    std::optional<std::size_t> orderIndex;

    if (statement.orderBy) {
        orderIndex = findColumnIndex(
            table,
            statement.orderBy->columnName
        );

        // For DISTINCT, ORDER BY must be on
        // one of the projected columns.
        if (statement.distinct &&
            std::find(
                selectedIndices.begin(),
                selectedIndices.end(),
                *orderIndex
            ) == selectedIndices.end()) {

            throw std::invalid_argument(
                "DISTINCT ORDER BY column must "
                "appear in SELECT output."
            );
        }
    }

    // 3. Validate all WHERE comparisons before
    // scanning records, even if the table is empty.
    std::vector<std::optional<std::size_t>>
        filterIndices;

    filterIndices.reserve(statement.filter.size());

    for (const auto& term : statement.filter) {
        if (term.operation ==
            sql::FilterOperator::Comparison) {

            if (!term.comparison) {
                throw std::invalid_argument(
                    "Invalid comparison expression."
                );
            }

            filterIndices.push_back(
                resolveCondition(
                    table,
                    term.comparison
                )
            );
        }
        else {
            filterIndices.push_back(std::nullopt);
        }
    }

    // Compatibility with older simple-condition
    // AST objects constructed without filter terms.
    const auto legacyWhereIndex =
        statement.filter.empty()
            ? resolveCondition(table, statement.where)
            : std::optional<std::size_t>{};

    // 4. Evaluate boolean expression in postfix
    // notation using a stack.
    auto matches = [&](const db::Row& row) -> bool {
        if (statement.filter.empty()) {
            return matchesCondition(
                row,
                statement.where,
                legacyWhereIndex
            );
        }

        std::vector<bool> stack;
        stack.reserve(statement.filter.size());

        for (std::size_t i = 0;
             i < statement.filter.size();
             ++i) {

            const auto& term = statement.filter[i];

            if (term.operation ==
                sql::FilterOperator::Comparison) {

                const auto& condition =
                    *term.comparison;

                const bool matched = compareValues(
                    row[*filterIndices[i]],
                    condition.value,
                    condition.operation
                );

                stack.push_back(matched);
            }
            else {
                if (stack.size() < 2) {
                    throw std::invalid_argument(
                        "Malformed boolean expression."
                    );
                }

                const bool right = stack.back();
                stack.pop_back();

                const bool left = stack.back();
                stack.pop_back();

                if (term.operation ==
                    sql::FilterOperator::And) {

                    stack.push_back(left && right);
                }
                else {
                    stack.push_back(left || right);
                }
            }
        }

        if (stack.size() != 1) {
            throw std::invalid_argument(
                "Malformed boolean expression."
            );
        }

        return stack.back();
    };

    // 5. Filter records without modifying the
    // original table.
    std::vector<const db::Row*> matchingRows;

    
    for (const db::Row* rowPointer : candidateRows) {
        const db::Row& row = *rowPointer;

        if (matches(row)) {
            matchingRows.push_back(&row);
        }
    }

    // 6. Sort matching rows when ORDER BY exists.
    if (orderIndex) {
        const std::size_t index = *orderIndex;
        const bool descending =
            statement.orderBy->descending;

        std::stable_sort(
            matchingRows.begin(),
            matchingRows.end(),
            [index, descending](
                const db::Row* a,
                const db::Row* b
            ) {
                const db::Value& left = (*a)[index];
                const db::Value& right = (*b)[index];

                // Values have the same column type.
                // std::variant provides ordering.
                if (descending) {
                    return right < left;
                }

                return left < right;
            }
        );
    }

    // 7. Project columns, remove duplicates,
    // and apply the LIMIT.
    std::set<db::Row> seen;

    for (const db::Row* original : matchingRows) {
        if (statement.limit &&
            result.rows.size() >= *statement.limit) {
            break;
        }

        db::Row projected;
        projected.reserve(selectedIndices.size());

        for (std::size_t index : selectedIndices) {
            projected.push_back((*original)[index]);
        }

        if (statement.distinct) {
            // Skip duplicate projected rows.
            if (!seen.insert(projected).second) {
                continue;
            }
        }

        result.rows.push_back(
            std::move(projected)
        );
    }

    result.affectedRows = result.rows.size();

    result.message =
        std::to_string(result.affectedRows) +
        (result.affectedRows == 1
            ? " row returned."
            : " rows returned.");

    return result;
}

QueryResult QueryExecutor::executeUpdate(
    const sql::UpdateStatement& statement
) {
    db::Table& table =
        database_.getTable(statement.tableName);

    // Validate SET before changing data.
    const std::size_t targetIndex =
        findColumnIndex(table, statement.columnName);

    validateValueType(
        table.columns()[targetIndex].type,
        statement.newValue
    );

    // Validate WHERE even if the table is empty.
    const auto conditionIndex =
        resolveCondition(table, statement.where);

    // Work on a separate copy for atomicity.
    std::vector<db::Row> replacement = table.rows();

    std::size_t updated = 0;

    for (auto& row : replacement) {
        if (!matchesCondition(
                row,
                statement.where,
                conditionIndex
            )) {

            continue;
        }

        row[targetIndex] = statement.newValue;
        ++updated;
    }

    // Commit only after all changes succeeded.
    if (updated > 0) {
        table.replaceRows(std::move(replacement));
    }

    QueryResult result;
    result.affectedRows = updated;
    result.message =
        std::to_string(updated) +
        (updated == 1
            ? " row updated."
            : " rows updated.");

    return result;
}

QueryResult QueryExecutor::executeDelete(
    const sql::DeleteStatement& statement
) {
    db::Table& table =
        database_.getTable(statement.tableName);

    const auto conditionIndex =
        resolveCondition(table, statement.where);

    std::vector<db::Row> remaining;
    remaining.reserve(table.rowCount());

    std::size_t deleted = 0;

    for (const auto& row : table.rows()) {
        if (matchesCondition(
                row,
                statement.where,
                conditionIndex
            )) {

            ++deleted;
        }
        else {
            remaining.push_back(row);
        }
    }

    // Commit after the entire table has been scanned.
    if (deleted > 0) {
        table.replaceRows(std::move(remaining));
    }

    QueryResult result;
    result.affectedRows = deleted;
    result.message =
        std::to_string(deleted) +
        (deleted == 1
            ? " row deleted."
            : " rows deleted.");

    return result;
}


QueryResult QueryExecutor::executeAggregateSelect(
    const sql::SelectStatement& statement
) {
    const db::Table& table =
        database_.getTable(statement.tableName);

    if (statement.selectAll || statement.items.empty()) {
        throw std::invalid_argument(
            "Aggregate queries require explicit SELECT items."
        );
    }

    // Resolve and validate the grouping column.
    std::optional<std::size_t> groupIndex;

    if (statement.groupBy) {
        groupIndex = findColumnIndex(
            table, *statement.groupBy
        );
    }

    auto validateAggregate = [&](const sql::AggregateExpression& a) {
        if (a.countAll) {
            if (a.function != sql::AggregateFunction::Count) {
                throw std::invalid_argument(
                    "Only COUNT supports *."
                );
            }
            return;
        }

        const auto index =
            findColumnIndex(table, a.columnName);

        if ((a.function == sql::AggregateFunction::Sum ||
             a.function == sql::AggregateFunction::Avg) &&
            table.columns()[index].type !=
                db::ColumnType::Integer) {

            throw std::invalid_argument(
                "SUM and AVG require INTEGER columns."
            );
        }
    };

    for (const auto& item : statement.items) {
        if (item.aggregate) {
            validateAggregate(*item.aggregate);
        }
        else if (item.column) {
            const auto columnIndex =
                findColumnIndex(table, *item.column);

            if (!groupIndex || columnIndex != *groupIndex) {
                throw std::invalid_argument(
                    "Non-aggregate SELECT columns must "
                    "appear in GROUP BY."
                );
            }
        }
        else {
            throw std::invalid_argument(
                "Invalid SELECT expression."
            );
        }
    }

    if (statement.having) {
        validateAggregate(statement.having->aggregate);
    }

    // Sorting grouped results currently supports
    // the GROUP BY column.
    if (statement.orderBy) {
        if (!groupIndex ||
            findColumnIndex(
                table,
                statement.orderBy->columnName
            ) != *groupIndex) {

            throw std::invalid_argument(
                "Aggregate ORDER BY must use "
                "the GROUP BY column."
            );
        }
    }

    // Reuse the existing WHERE execution machinery
    // to obtain all rows that pass filtering.
    sql::SelectStatement filteredQuery = statement;

    filteredQuery.selectAll = true;
    filteredQuery.distinct = false;
    filteredQuery.columns.clear();
    filteredQuery.items.clear();

    filteredQuery.groupBy.reset();
    filteredQuery.having.reset();
    filteredQuery.orderBy.reset();
    filteredQuery.limit.reset();
    filteredQuery.join.reset();

    QueryResult filtered = executeSelect(filteredQuery);

    // Associate each group key with its matching rows.
    using GroupRows = std::vector<const db::Row*>;

    std::map<db::Value, GroupRows> groups;

    if (!groupIndex) {
        // Ungrouped aggregate queries produce one
        // aggregate row even for empty input.
        groups[db::Value{std::monostate{}}] = {};
    }

    for (const auto& row : filtered.rows) {
        const db::Value key = groupIndex
            ? row[*groupIndex]
            : db::Value{std::monostate{}};

        groups[key].push_back(&row);
    }

    auto computeAggregate = [&](
        const sql::AggregateExpression& expression,
        const GroupRows& rows
    ) -> db::Value {
        if (expression.countAll) {
            return static_cast<std::int64_t>(rows.size());
        }

        const std::size_t index =
            findColumnIndex(table, expression.columnName);

        std::int64_t count = 0;
        std::int64_t integerSum = 0;
        long double averageSum = 0.0L;

        std::optional<db::Value> extreme;

        for (const db::Row* row : rows) {
            const db::Value& value = (*row)[index];

            if (std::holds_alternative<std::monostate>(
                    value)) {
                continue;
            }

            ++count;

            if (expression.function ==
                    sql::AggregateFunction::Sum ||
                expression.function ==
                    sql::AggregateFunction::Avg) {

                const std::int64_t number =
                    std::get<std::int64_t>(value);

                if (expression.function ==
                    sql::AggregateFunction::Sum) {

                    const auto maximum =
                        std::numeric_limits<std::int64_t>::max();

                    const auto minimum =
                        std::numeric_limits<std::int64_t>::min();

                    if ((number > 0 &&
                         integerSum > maximum - number) ||
                        (number < 0 &&
                         integerSum < minimum - number)) {

                        throw std::overflow_error(
                            "SUM integer overflow."
                        );
                    }

                    integerSum += number;
                }
                else {
                    averageSum +=
                        static_cast<long double>(number);
                }
            }

            if (expression.function ==
                    sql::AggregateFunction::Min) {

                if (!extreme || value < *extreme) {
                    extreme = value;
                }
            }

            if (expression.function ==
                    sql::AggregateFunction::Max) {

                if (!extreme || *extreme < value) {
                    extreme = value;
                }
            }
        }

        switch (expression.function) {
            case sql::AggregateFunction::Count:
                return count;

            case sql::AggregateFunction::Sum:
                if (count == 0) {
                    return std::monostate{};
                }
                return integerSum;

            case sql::AggregateFunction::Avg:
                if (count == 0) {
                    return std::monostate{};
                }
                return static_cast<double>(
                    averageSum /
                    static_cast<long double>(count)
                );

            case sql::AggregateFunction::Min:
            case sql::AggregateFunction::Max:
                return extreme.value_or(
                    db::Value{std::monostate{}}
                );
        }

        throw std::invalid_argument(
            "Unknown aggregate function."
        );
    };

    auto aggregateName = [](
        const sql::AggregateExpression& a
    ) -> std::string {
        std::string functionName;

        switch (a.function) {
            case sql::AggregateFunction::Count:
                functionName = "COUNT";
                break;
            case sql::AggregateFunction::Sum:
                functionName = "SUM";
                break;
            case sql::AggregateFunction::Avg:
                functionName = "AVG";
                break;
            case sql::AggregateFunction::Min:
                functionName = "MIN";
                break;
            case sql::AggregateFunction::Max:
                functionName = "MAX";
                break;
        }

        return functionName + "(" +
            (a.countAll ? "*" : a.columnName) + ")";
    };

    QueryResult result;

    for (const auto& item : statement.items) {
        result.columnNames.push_back(
            item.column
                ? *item.column
                : aggregateName(*item.aggregate)
        );
    }

    // Keep group keys separate so sorting can use
    // them even when they aren't projected.
    std::vector<std::pair<db::Value, db::Row>> output;

    for (const auto& entry : groups) {
        const db::Value& groupKey = entry.first;
        const GroupRows& rows = entry.second;

        // HAVING is evaluated after grouping.
        if (statement.having) {
            const auto actual = computeAggregate(
                statement.having->aggregate, rows
            );

            if (!compareValues(
                    actual,
                    statement.having->value,
                    statement.having->operation
                )) {
                continue;
            }
        }

        db::Row projected;

        for (const auto& item : statement.items) {
            if (item.column) {
                projected.push_back(groupKey);
            }
            else {
                projected.push_back(
                    computeAggregate(*item.aggregate, rows)
                );
            }
        }

        output.emplace_back(
            groupKey, std::move(projected)
        );
    }

    if (statement.orderBy) {
        const bool descending =
            statement.orderBy->descending;

        std::stable_sort(
            output.begin(),
            output.end(),
            [descending](const auto& a, const auto& b) {
                return descending
                    ? b.first < a.first
                    : a.first < b.first;
            }
        );
    }

    std::set<db::Row> seen;

    for (auto& entry : output) {
        if (statement.limit &&
            result.rows.size() >= *statement.limit) {
            break;
        }

        if (statement.distinct &&
            !seen.insert(entry.second).second) {
            continue;
        }

        result.rows.push_back(
            std::move(entry.second)
        );
    }

    result.affectedRows = result.rows.size();

    result.message =
        std::to_string(result.affectedRows) +
        (result.affectedRows == 1
            ? " row returned."
            : " rows returned.");

    return result;
}


} // namespace engine
