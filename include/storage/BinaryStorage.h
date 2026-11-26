#ifndef STORAGE_BINARY_STORAGE_H
#define STORAGE_BINARY_STORAGE_H

#include "db/Database.h"

#include <filesystem>

namespace storage {

class BinaryStorage {
public:
    // Save all schemas and records.
    static void save(
        const db::Database& database,
        const std::filesystem::path& path
    );

    // Load a complete database from a file.
    // The destination is unchanged if loading fails.
    static void load(
        db::Database& database,
        const std::filesystem::path& path
    );
};

} // namespace storage

#endif
