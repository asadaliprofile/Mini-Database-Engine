#include "db/Table.h"

#include <stdexcept>
#include <unordered_set>
#include <utility>
#include <iomanip>
#include <sstream>
#include <set>

namespace db {

std::string valueToString(const Value& value) {
    if (std::holds_alternative<std::monostate>(value)) {
        return "NULL";
    }

    if (const auto* integer =
            std::get_if<std::int64_t>(&value)) {
        return std::to_string(*integer);
    }

    if (const auto* text =
            std::get_if<std::string>(&value)) {
        return *text;
    }

    std::ostringstream output;
    output << std::setprecision(12)
           << std::get<double>(value);

    return output.str();
}

Table::Table(
    std::string name,
    std::vector<Column> columns
)
    : name_(std::move(name)),
      columns_(std::move(columns)) {

    if (name_.empty()) {
        throw std::invalid_argument(
            "Table name cannot be empty."
        );
    }

    if (columns_.empty()) {
        throw std::invalid_argument(
            "Table must have at least one column."
        );
    }

    std::unordered_set<std::string> names;
    std::size_t primaryKeyCount = 0;

    for (const auto& column : columns_) {
        if (column.name.empty()) {
            throw std::invalid_argument(
                "Column name cannot be empty."
            );
        }

        if (!names.insert(column.name).second) {
            throw std::invalid_argument(
                "Duplicate column name: " + column.name
            );
        }

        if (column.primaryKey) {
            ++primaryKeyCount;
        }
    }

    if (primaryKeyCount > 1) {
        throw std::invalid_argument(
            "Only one primary key column is supported."
        );
    }


    // Primary keys receive indexes automatically.
    for (const auto& column : columns_) {
        if (column.primaryKey) {
            createIndex(column.name);
        }
    }

}

const std::string& Table::name() const noexcept {
    return name_;
}

const std::vector<Column>&
Table::columns() const noexcept {
    return columns_;
}

const std::vector<Row>& Table::rows() const noexcept {
    return rows_;
}

std::size_t Table::rowCount() const noexcept {
    return rows_.size();
}

void Table::validateRow(const Row& row) const {
    if (row.size() != columns_.size()) {
        throw std::invalid_argument(
            "Number of values does not match columns."
        );
    }

    for (std::size_t i = 0; i < row.size(); ++i) {
        const auto& column = columns_[i];
        const auto& value = row[i];

        const bool isNull =
            std::holds_alternative<std::monostate>(
                value
            );

        // PRIMARY KEY implicitly requires NOT NULL.
        if (isNull) {
            if (column.notNull || column.primaryKey) {
                throw std::invalid_argument(
                    "NULL is not allowed in column: " +
                    column.name
                );
            }

            continue;
        }

        const bool validInteger =
            column.type == ColumnType::Integer &&
            std::holds_alternative<std::int64_t>(
                value
            );

        const bool validText =
            column.type == ColumnType::Text &&
            std::holds_alternative<std::string>(
                value
            );

        if (!validInteger && !validText) {
            throw std::invalid_argument(
                "Invalid value type for column: " +
                column.name
            );
        }
    }
}


void Table::validateAllRows(
    const std::vector<Row>& rows
) const {
    // Validate every row before checking uniqueness.
    for (const auto& row : rows) {
        validateRow(row);
    }

    // Check each unique or primary-key column.
    for (std::size_t columnIndex = 0;
         columnIndex < columns_.size();
         ++columnIndex) {

        const auto& column = columns_[columnIndex];

        if (!column.unique && !column.primaryKey) {
            continue;
        }

        std::set<Value> seen;

        for (const auto& row : rows) {
            const Value& value = row[columnIndex];

            // Multiple NULLs are allowed for UNIQUE,
            // unless NOT NULL is also specified.
            if (std::holds_alternative<std::monostate>(
                    value)) {
                continue;
            }

            if (!seen.insert(value).second) {
                throw std::invalid_argument(
                    "Duplicate value violates "
                    "UNIQUE constraint: " +
                    column.name
                );
            }
        }
    }
}

void Table::insert(Row row) {
    validateRow(row);

    for (std::size_t columnIndex = 0;
         columnIndex < columns_.size();
         ++columnIndex) {

        const auto& column = columns_[columnIndex];

        if (!column.unique && !column.primaryKey) {
            continue;
        }

        const Value& incoming = row[columnIndex];

        if (std::holds_alternative<std::monostate>(
                incoming)) {
            continue;
        }

        for (const auto& existing : rows_) {
            if (existing[columnIndex] == incoming) {
                throw std::invalid_argument(
                    "Duplicate value violates "
                    "UNIQUE constraint: " +
                    column.name
                );
            }
        }
    }

    const std::size_t newPosition = rows_.size();

    // Append the new row before registering its
    // position in each active index.
    rows_.push_back(std::move(row));

    try {
        for (auto& entry : indexes_) {
            const std::size_t columnIndex =
                columnPosition(entry.first);

            const Value& key =
                rows_.back()[columnIndex];

            if (std::holds_alternative<std::monostate>(
                    key)) {
                continue;
            }

            entry.second->insert(
                key, newPosition
            );
        }
    }
    catch (...) {
        // Roll back the appended row, then restore
        // index consistency by rebuilding.
        rows_.pop_back();

        auto rebuilt = buildIndexes(rows_);
        indexes_.swap(rebuilt);

        throw;
    }
}

void Table::replaceRows(std::vector<Row> rows) {
    // Validate every proposed row and constraint.
    validateAllRows(rows);

    // Prepare replacement indexes before changing
    // any existing table data.
    IndexMap rebuilt = buildIndexes(rows);

    // Commit the rows and indexes together.
    rows_.swap(rows);
    indexes_.swap(rebuilt);
}

std::size_t Table::columnPosition(
    const std::string& columnName
) const {
    for (std::size_t i = 0;
         i < columns_.size();
         ++i) {

        if (columns_[i].name == columnName) {
            return i;
        }
    }

    throw std::invalid_argument(
        "Unknown column: " + columnName
    );
}

void Table::createIndex(
    const std::string& columnName
) {
    const std::size_t position =
        columnPosition(columnName);

    if (hasIndex(columnName)) {
        throw std::invalid_argument(
            "Index already exists for column: " +
            columnName
        );
    }

    auto index = std::make_unique<BPlusTree>();

    for (std::size_t rowIndex = 0;
         rowIndex < rows_.size();
         ++rowIndex) {

        const Value& key = rows_[rowIndex][position];

        if (std::holds_alternative<std::monostate>(
                key)) {
            continue;
        }

        index->insert(key, rowIndex);
    }

    indexes_.emplace(
        columnName, std::move(index)
    );
}

bool Table::hasIndex(
    const std::string& columnName
) const {
    return indexes_.find(columnName) !=
           indexes_.end();
}

std::optional<std::vector<std::size_t>>
Table::indexedLookup(
    const std::string& columnName,
    const Value& key
) const {
    const auto iterator = indexes_.find(columnName);

    if (iterator == indexes_.end()) {
        return std::nullopt;
    }

    if (std::holds_alternative<std::monostate>(key)) {
        return std::vector<std::size_t>{};
    }

    return iterator->second->find(key);
}

std::optional<std::vector<std::size_t>>
Table::indexedRange(
    const std::string& columnName,
    const Value& minimum,
    const Value& maximum
) const {
    const auto iterator = indexes_.find(columnName);

    if (iterator == indexes_.end()) {
        return std::nullopt;
    }

    if (std::holds_alternative<std::monostate>(minimum) ||
        std::holds_alternative<std::monostate>(maximum)) {

        return std::vector<std::size_t>{};
    }

    return iterator->second->range(
        minimum, maximum
    );
}

Table::IndexMap Table::buildIndexes(
    const std::vector<Row>& rows
) const {
    IndexMap rebuilt;

    for (const auto& entry : indexes_) {
        const std::string& columnName = entry.first;

        const std::size_t position =
            columnPosition(columnName);

        auto index = std::make_unique<BPlusTree>();

        for (std::size_t i = 0;
             i < rows.size();
             ++i) {

            const Value& key = rows[i][position];

            if (std::holds_alternative<std::monostate>(
                    key)) {
                continue;
            }

            index->insert(key, i);
        }

        rebuilt.emplace(
            columnName, std::move(index)
        );
    }

    return rebuilt;
}

std::vector<std::string> Table::indexedColumns() const {
    std::vector<std::string> names;
    names.reserve(indexes_.size());

    for (const auto& entry : indexes_) {
        names.push_back(entry.first);
    }

    return names;
}


} // namespace db
