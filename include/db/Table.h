#ifndef DB_TABLE_H
#define DB_TABLE_H

#include "db/Value.h"

#include <cstddef>
#include <string>
#include <vector>

#include "db/BPlusTree.h"

#include <memory>
#include <optional>
#include <unordered_map>

namespace db {

class Table {
public:
    Table(
        std::string name,
        std::vector<Column> columns
    );

    const std::string& name() const noexcept;
    const std::vector<Column>& columns() const noexcept;
    const std::vector<Row>& rows() const noexcept;

    void insert(Row row);

    void replaceRows(std::vector<Row> rows);

    std::size_t rowCount() const noexcept;


    void createIndex(const std::string& columnName);

    bool hasIndex(const std::string& columnName) const;

    std::vector<std::string> indexedColumns() const;


    std::optional<std::vector<std::size_t>> indexedLookup(
        const std::string& columnName,
        const Value& key
    ) const;

    std::optional<std::vector<std::size_t>> indexedRange(
        const std::string& columnName,
        const Value& minimum,
        const Value& maximum
    ) const;


private:
    std::string name_;
    std::vector<Column> columns_;
    std::vector<Row> rows_;

    void validateRow(const Row& row) const;

    void validateAllRows(
        const std::vector<Row>& rows
    ) const;

    using IndexMap =
        std::unordered_map<
            std::string,
            std::unique_ptr<BPlusTree>
        >;

    IndexMap indexes_;

    std::size_t columnPosition(
        const std::string& columnName
    ) const;

    IndexMap buildIndexes(
        const std::vector<Row>& rows
    ) const;

};

} // namespace db

#endif
