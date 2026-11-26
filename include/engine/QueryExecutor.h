#ifndef ENGINE_QUERY_EXECUTOR_H
#define ENGINE_QUERY_EXECUTOR_H

#include "db/Database.h"
#include "sql/AST.h"

#include <cstddef>
#include <string>
#include <vector>

namespace engine {

// A result can represent either a query result
// or a successful table modification.
struct QueryResult {
    std::vector<std::string> columnNames;
    std::vector<db::Row> rows;

    std::size_t affectedRows = 0;
    std::string message;
};

class QueryExecutor {
public:
    explicit QueryExecutor(db::Database& database);

    QueryResult execute(
        const sql::Statement& statement
    );

private:
    db::Database& database_;

    QueryResult executeCreate(
        const sql::CreateTableStatement& statement
    );

    QueryResult executeInsert(
        const sql::InsertStatement& statement
    );

    QueryResult executeSelect(
        const sql::SelectStatement& statement
    );

    QueryResult executeUpdate(
        const sql::UpdateStatement& statement
    );

    QueryResult executeDelete(
        const sql::DeleteStatement& statement
    );

    QueryResult executeAggregateSelect(
        const sql::SelectStatement& statement
    );

};

} // namespace engine

#endif
