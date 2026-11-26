#ifndef DB_DATABASE_H
#define DB_DATABASE_H

#include "db/Table.h"

#include <string>
#include <unordered_map>
#include <vector>

namespace db {

class Database {
public:
    void createTable(
        const std::string& name,
        std::vector<Column> columns
    );

    bool hasTable(const std::string& name) const;

    Table& getTable(const std::string& name);

    const Table& getTable(
        const std::string& name
    ) const;

    std::vector<std::string> listTables() const;

private:
    std::unordered_map<std::string, Table> tables_;
};

} // namespace db

#endif
