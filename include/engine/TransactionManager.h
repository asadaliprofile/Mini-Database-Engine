#ifndef ENGINE_TRANSACTION_MANAGER_H
#define ENGINE_TRANSACTION_MANAGER_H

#include "db/Database.h"

#include <optional>

namespace engine {

class TransactionManager {
public:
    explicit TransactionManager(db::Database& database);

    void begin();
    void commit();
    void rollback();

    bool isActive() const noexcept;

    // A transaction manager belongs to one
    // database instance and must not be copied.
    TransactionManager(const TransactionManager&) = delete;
    TransactionManager& operator=(
        const TransactionManager&
    ) = delete;

private:
    db::Database& database_;

    // Stores the database state before BEGIN.
    std::optional<db::Database> snapshot_;

    static db::Database cloneDatabase(
        const db::Database& source
    );
};

} // namespace engine

#endif
