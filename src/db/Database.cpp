#include "db/Database.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace db {

void Database::createTable(
    const std::string& name,
    std::vector<Column> columns
) {
    if (hasTable(name)) {
        throw std::invalid_argument(
            "Table already exists: " + name
        );
    }

    Table table(name, std::move(columns));

    tables_.emplace(name, std::move(table));
}

bool Database::hasTable(
    const std::string& name
) const {
    return tables_.find(name) != tables_.end();
}

Table& Database::getTable(
    const std::string& name
) {
    const auto it = tables_.find(name);

    if (it == tables_.end()) {
        throw std::out_of_range(
            "Table not found: " + name
        );
    }

    return it->second;
}

const Table& Database::getTable(
    const std::string& name
) const {
    const auto it = tables_.find(name);

    if (it == tables_.end()) {
        throw std::out_of_range(
            "Table not found: " + name
        );
    }

    return it->second;
}

std::vector<std::string>
Database::listTables() const {
    std::vector<std::string> names;

    names.reserve(tables_.size());

    for (const auto& entry : tables_) {
        names.push_back(entry.first);
    }

    std::sort(names.begin(), names.end());

    return names;
}

} // namespace db
