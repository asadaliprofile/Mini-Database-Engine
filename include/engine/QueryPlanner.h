#ifndef ENGINE_QUERY_PLANNER_H
#define ENGINE_QUERY_PLANNER_H

#include "db/Database.h"
#include "db/Table.h"
#include "sql/AST.h"

#include <cstddef>
#include <string>
#include <vector>

namespace engine {

enum class AccessPath {
    TableScan,
    IndexLookup,
    IndexRange
};

struct QueryPlan {
    AccessPath accessPath = AccessPath::TableScan;

    std::string description = "TABLE SCAN";

    // Candidate row positions in original table order.
    std::vector<std::size_t> rowPositions;
};

class QueryPlanner {
public:
    static QueryPlan choose(
        const db::Table& table,
        const sql::SelectStatement& statement
    );

    static std::string explain(
        const db::Database& database,
        const sql::SelectStatement& statement
    );
};

} // namespace engine

#endif
