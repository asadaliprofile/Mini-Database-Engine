#include "db/Database.h"
#include "db/Value.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"
#include "storage/BinaryStorage.h"
#include "storage/RecoveryManager.h"

#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace fs = std::filesystem;

using namespace std;

engine::QueryResult runSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());

    return executor.execute(parser.parse());
}

vector<char> readBytes(const fs::path& path) {
    ifstream input(path, ios::binary);

    if (!input) {
        throw runtime_error("Cannot open test file.");
    }

    return vector<char>(
        istreambuf_iterator<char>(input),
        istreambuf_iterator<char>()
    );
}

void writeBytes(
    const fs::path& path,
    const vector<char>& bytes
) {
    ofstream output(path, ios::binary | ios::trunc);

    if (!output) {
        throw runtime_error("Cannot write test file.");
    }

    output.write(
        bytes.data(),
        static_cast<streamsize>(bytes.size())
    );

    if (!output) {
        throw runtime_error("Test file write failed.");
    }
}

bool loadFails(
    db::Database& database,
    const fs::path& path
) {
    try {
        storage::BinaryStorage::load(
            database, path
        );
        return false;
    }
    catch (const exception&) {
        return true;
    }
}

int main() {
    int passed = 0;
    int failed = 0;

    auto test = [&](
        const string& name,
        const function<bool()>& check
    ) {
        try {
            const bool success = check();

            cout << (success ? "[PASS] " : "[FAIL] ")
                 << name << '\n';

            if (success) {
                ++passed;
            }
            else {
                ++failed;
            }
        }
        catch (const exception& error) {
            cout << "[FAIL] " << name
                 << " -- " << error.what() << '\n';
            ++failed;
        }
    };

    // Create an isolated directory for this run.
    const auto nonce =
        chrono::steady_clock::now()
            .time_since_epoch()
            .count();

    const fs::path directory =
        fs::temp_directory_path() /
        ("mini_database_recovery_" +
         to_string(nonce));

    fs::create_directories(directory);

    const fs::path mainFile =
        directory / "main.db";

    db::Database original;
    engine::QueryExecutor executor(original);

    runSQL(
        executor,
        "CREATE TABLE accounts ("
        "id INTEGER PRIMARY KEY, "
        "owner TEXT NOT NULL, "
        "balance INTEGER);"
    );

    runSQL(
        executor,
        "INSERT INTO accounts VALUES "
        "(1, 'Asad', 1000);"
    );

    runSQL(
        executor,
        "INSERT INTO accounts VALUES "
        "(2, 'Ali', NULL);"
    );

    storage::BinaryStorage::save(
        original, mainFile
    );

    test("Saved database file exists", [&] {
        return fs::exists(mainFile);
    });

    const auto savedBytes = readBytes(mainFile);

    test("New file contains checksum trailer", [&] {
        return savedBytes.size() >= 24;
    });

    test("New file uses format version 2", [&] {
        return static_cast<unsigned char>(
                   savedBytes[8]
               ) == 2 &&
               savedBytes[9] == 0 &&
               savedBytes[10] == 0 &&
               savedBytes[11] == 0;
    });

    test("Valid checksum permits loading", [&] {
        db::Database loaded;

        storage::BinaryStorage::load(
            loaded, mainFile
        );

        return loaded.hasTable("accounts") &&
               loaded.getTable("accounts")
                   .rowCount() == 2;
    });

    test("NULL values survive new format", [&] {
        db::Database loaded;

        storage::BinaryStorage::load(
            loaded, mainFile
        );

        const auto& rows =
            loaded.getTable("accounts").rows();

        return holds_alternative<monostate>(
            rows[1][2]
        );
    });

    test("Constraints survive new format", [&] {
        db::Database loaded;

        storage::BinaryStorage::load(
            loaded, mainFile
        );

        const auto& columns =
            loaded.getTable("accounts").columns();

        return columns[0].primaryKey &&
               columns[1].notNull;
    });

    const fs::path corruptFile =
        directory / "checksum_corrupt.db";

    auto modified = savedBytes;

    // Modify a data byte without updating checksum.
    modified[modified.size() - 9] ^= 1;

    writeBytes(corruptFile, modified);

    test("Checksum detects changed payload", [&] {
        db::Database loaded;
        return loadFails(loaded, corruptFile);
    });

    const fs::path damagedChecksum =
        directory / "checksum_trailer.db";

    modified = savedBytes;
    modified.back() ^= 1;

    writeBytes(damagedChecksum, modified);

    test("Checksum detects changed trailer", [&] {
        db::Database loaded;
        return loadFails(loaded, damagedChecksum);
    });

    const fs::path truncatedFile =
        directory / "truncated.db";

    modified = savedBytes;
    modified.resize(modified.size() - 5);

    writeBytes(truncatedFile, modified);

    test("Truncated database is rejected", [&] {
        db::Database loaded;
        return loadFails(loaded, truncatedFile);
    });

    const fs::path legacyFile =
        directory / "legacy.db";

    modified = savedBytes;

    // Remove the checksum and change the version
    // to construct a valid legacy-format file.
    modified.resize(modified.size() - 8);
    modified[8] = 1;

    writeBytes(legacyFile, modified);

    test("Legacy version 1 remains readable", [&] {
        db::Database loaded;

        storage::BinaryStorage::load(
            loaded, legacyFile
        );

        return loaded.hasTable("accounts") &&
               loaded.getTable("accounts")
                   .rowCount() == 2;
    });

    // Prepare a newer database state.
    runSQL(
        executor,
        "UPDATE accounts SET balance = 1500 "
        "WHERE id = 1;"
    );

    const fs::path newerFile =
        directory / "newer.db";

    storage::BinaryStorage::save(
        original, newerFile
    );

    // Recover when the main file is absent
    // but its backup is still available.
    const fs::path backupCase =
        directory / "backup_case.db";

    fs::copy_file(
        mainFile,
        fs::path(backupCase.string() + ".bak")
    );

    test("Recover missing main file from backup", [&] {
        db::Database restored;

        const string source =
            storage::RecoveryManager::recover(
                restored, backupCase
            );

        return source == "backup" &&
               fs::exists(backupCase) &&
               restored.hasTable("accounts");
    });

    test("Recovered backup preserves original values", [&] {
        db::Database restored;

        storage::BinaryStorage::load(
            restored, backupCase
        );

        return get<int64_t>(
            restored.getTable("accounts")
                .rows()[0][2]
        ) == 1000;
    });

    const fs::path temporaryCase =
        directory / "temporary_case.db";

    fs::copy_file(
        newerFile,
        fs::path(temporaryCase.string() + ".tmp")
    );

    test("Recover completed temporary file", [&] {
        db::Database restored;

        const string source =
            storage::RecoveryManager::recover(
                restored, temporaryCase
            );

        return source == "temporary" &&
               get<int64_t>(
                   restored.getTable("accounts")
                       .rows()[0][2]
               ) == 1500;
    });

    // Recover a damaged main file using a backup.
    const fs::path damagedMain =
        directory / "damaged_main.db";

    fs::copy_file(corruptFile, damagedMain);

    fs::copy_file(
        mainFile,
        fs::path(damagedMain.string() + ".bak")
    );

    test("Recover corrupt main using backup", [&] {
        db::Database restored;

        const string source =
            storage::RecoveryManager::recover(
                restored, damagedMain
            );

        return source == "backup" &&
               restored.hasTable("accounts");
    });

    test("Damaged main file is preserved", [&] {
        return fs::exists(
            fs::path(damagedMain.string() + ".corrupt")
        );
    });

    test("Restored main file is readable", [&] {
        db::Database restored;

        storage::BinaryStorage::load(
            restored, damagedMain
        );

        return restored.hasTable("accounts");
    });

    test("Successful recovery removes backup", [&] {
        return !fs::exists(
            fs::path(damagedMain.string() + ".bak")
        );
    });

    // A valid main file takes priority over
    // stale backup and temporary candidates.
    const fs::path priorityCase =
        directory / "priority.db";

    fs::copy_file(mainFile, priorityCase);

    fs::copy_file(
        newerFile,
        fs::path(priorityCase.string() + ".bak")
    );

    fs::copy_file(
        newerFile,
        fs::path(priorityCase.string() + ".tmp")
    );

    test("Valid main file takes priority", [&] {
        db::Database restored;

        const string source =
            storage::RecoveryManager::recover(
                restored, priorityCase
            );

        return source == "main" &&
               get<int64_t>(
                   restored.getTable("accounts")
                       .rows()[0][2]
               ) == 1000;
    });

    // When no candidate is valid, recovery
    // must not replace an existing database.
    const fs::path failureCase =
        directory / "failure.db";

    fs::copy_file(corruptFile, failureCase);

    db::Database existing;
    existing.createTable(
        "sentinel",
        {{"id", db::ColumnType::Integer}}
    );

    test("Recovery rejects all-invalid candidates", [&] {
        try {
            (void)storage::RecoveryManager::recover(
                existing, failureCase
            );
            return false;
        }
        catch (const exception&) {
            return true;
        }
    });

    test("Failed recovery preserves memory", [&] {
        return existing.hasTable("sentinel") &&
               !existing.hasTable("accounts");
    });

    test("Failed LOAD preserves memory", [&] {
        return loadFails(existing, corruptFile) &&
               existing.hasTable("sentinel");
    });

    // An old-format file can be loaded and saved
    // again using the new checksummed format.
    test("Legacy file upgrades on SAVE", [&] {
        db::Database restored;

        storage::BinaryStorage::load(
            restored, legacyFile
        );

        const fs::path upgraded =
            directory / "upgraded.db";

        storage::BinaryStorage::save(
            restored, upgraded
        );

        const auto bytes = readBytes(upgraded);

        return bytes.size() >= 24 &&
               static_cast<unsigned char>(
                   bytes[8]
               ) == 2;
    });

    test("Recovered database supports SQL queries", [&] {
        db::Database restored;

        storage::BinaryStorage::load(
            restored, damagedMain
        );

        engine::QueryExecutor restoredExecutor(
            restored
        );

        const auto result = runSQL(
            restoredExecutor,
            "SELECT COUNT(*) FROM accounts;"
        );

        return result.rows.size() == 1 &&
               get<int64_t>(result.rows[0][0]) == 2;
    });

    cout << "\n===== RECOVERY TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    fs::remove_all(directory);

    return failed == 0 ? 0 : 1;
}
