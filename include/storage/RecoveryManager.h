#ifndef STORAGE_RECOVERY_MANAGER_H
#define STORAGE_RECOVERY_MANAGER_H

#include "db/Database.h"

#include <filesystem>
#include <string>

namespace storage {

class RecoveryManager {
public:
    // Recover a database from the main file or
    // a valid backup or temporary candidate.
    // Returns the source that was selected.
    static std::string recover(
        db::Database& database,
        const std::filesystem::path& path
    );
};

} // namespace storage

#endif
