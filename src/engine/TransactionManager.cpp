#include "engine/TransactionManager.h"

#include <stdexcept>
#include <utility>

namespace engine {

TransactionManager::TransactionManager(
    db::Database& database
)
    : database_(database) {
}

bool TransactionManager::isActive() const noexcept {
    return snapshot_.has_value();
}

db::Database TransactionManager::cloneDatabase(
    const db::Database& source
) {
    db::Database copy;

    for (const auto& tableName : source.listTables()) {
        const db::Table& original =
            source.getTable(tableName);

        // Copy the complete column schema,
        // including constraint definitions.
        copy.createTable(
            original.name(),
            original.columns()
        );

        db::Table& target =
            copy.getTable(tableName);

        // Restore all rows using the table's
        // existing validation machinery.
        target.replaceRows(original.rows());

        // Primary-key indexes already exist
        // because the Table constructor creates
        // them automatically.
        for (const auto& indexedColumn :
             original.indexedColumns()) {

            if (!target.hasIndex(indexedColumn)) {
                target.createIndex(indexedColumn);
            }
        }
    }

    return copy;
}

void TransactionManager::begin() {
    if (isActive()) {
        throw std::logic_error(
            "A transaction is already active."
        );
    }

    // Construct a complete snapshot before
    // marking the transaction as active.
    db::Database copy = cloneDatabase(database_);

    snapshot_.emplace(std::move(copy));
}

void TransactionManager::commit() {
    if (!isActive()) {
        throw std::logic_error(
            "No active transaction to commit."
        );
    }

    // The working database already contains
    // the changes. Discard the old snapshot.
    snapshot_.reset();
}

void TransactionManager::rollback() {
    if (!isActive()) {
        throw std::logic_error(
            "No active transaction to roll back."
        );
    }

    // Replace the contents of the original
    // database object, preserving references
    // held by the query executor.
    database_ = std::move(*snapshot_);

    snapshot_.reset();
}

} // namespace engine
