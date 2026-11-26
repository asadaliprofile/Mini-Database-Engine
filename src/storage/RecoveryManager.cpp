#include "storage/RecoveryManager.h"
#include "storage/BinaryStorage.h"

#include <filesystem>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace storage {

namespace {

namespace fs = std::filesystem;

bool tryLoad(
    const fs::path& path,
    db::Database& destination
) {
    if (!fs::exists(path)) {
        return false;
    }

    try {
        BinaryStorage::load(destination, path);
        return true;
    }
    catch (const std::exception&) {
        return false;
    }
}

void restoreCandidate(
    const fs::path& candidate,
    const fs::path& destination
) {
    const fs::path staging =
        fs::path(destination.string() + ".recovery");

    const fs::path damaged =
        fs::path(destination.string() + ".corrupt");

    if (fs::exists(staging)) {
        throw std::runtime_error(
            "Recovery staging file already exists."
        );
    }

    // Do not overwrite previously preserved
    // damaged data without user intervention.
    if (fs::exists(destination) && fs::exists(damaged)) {
        throw std::runtime_error(
            "A preserved corrupt file already exists."
        );
    }

    fs::copy_file(
        candidate,
        staging,
        fs::copy_options::none
    );

    // Verify the copied candidate before changing
    // the destination file.
    db::Database verified;

    try {
        BinaryStorage::load(verified, staging);
    }
    catch (...) {
        std::error_code error;
        fs::remove(staging, error);
        throw;
    }

    bool movedDamagedFile = false;

    try {
        if (fs::exists(destination)) {
            fs::rename(destination, damaged);
            movedDamagedFile = true;
        }

        fs::rename(staging, destination);
    }
    catch (...) {
        std::error_code error;

        if (movedDamagedFile &&
            !fs::exists(destination, error)) {

            fs::rename(damaged, destination, error);
        }

        fs::remove(staging, error);
        throw;
    }
}

} // namespace

std::string RecoveryManager::recover(
    db::Database& database,
    const fs::path& path
) {
    if (path.empty()) {
        throw std::invalid_argument(
            "Recovery path cannot be empty."
        );
    }

    const fs::path backup =
        fs::path(path.string() + ".bak");

    const fs::path temporary =
        fs::path(path.string() + ".tmp");

    db::Database recovered;

    std::string source;
    fs::path selected;

    // The main file represents the previously
    // completed save, when it is valid.
    if (tryLoad(path, recovered)) {
        source = "main";
        selected = path;
    }
    else if (tryLoad(backup, recovered)) {
        source = "backup";
        selected = backup;
    }
    else if (tryLoad(temporary, recovered)) {
        source = "temporary";
        selected = temporary;
    }
    else {
        throw std::runtime_error(
            "Recovery failed: no valid database "
            "file, backup, or temporary file."
        );
    }

    // Repair the main database path if necessary.
    if (selected != path) {
        restoreCandidate(selected, path);
    }
    
    // The restored database is now valid.
    // Install its contents before cleanup.
    database = std::move(recovered);

    // Remove leftover artifacts without changing
    // the success of the recovered database.
    std::error_code cleanupError;

    fs::remove(backup, cleanupError);

    cleanupError.clear();

    fs::remove(temporary, cleanupError);

    return source;

}

} // namespace storage
