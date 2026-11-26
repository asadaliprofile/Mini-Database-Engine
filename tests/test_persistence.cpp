#include "db/Database.h"
#include "db/Value.h"
#include "engine/QueryExecutor.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"
#include "storage/BinaryStorage.h"

#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <string>
#include <variant>
#include <vector>

using namespace std;
namespace fs = std::filesystem;

engine::QueryResult runSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());
    return executor.execute(parser.parse());
}

bool rejectsSQL(
    engine::QueryExecutor& executor,
    const string& query
) {
    try {
        (void)runSQL(executor, query);
        return false;
    }
    catch (const exception&) {
        return true;
    }
}

bool rejectsLoad(
    db::Database& database,
    const fs::path& path
) {
    try {
        storage::BinaryStorage::load(database, path);
        return false;
    }
    catch (const exception&) {
        return true;
    }
}

int main() {
    int passed = 0;
    int failed = 0;

    auto check = [&](bool condition, const string& name) {
        cout << (condition ? "[PASS] " : "[FAIL] ")
             << name << '\n';

        if (condition) ++passed;
        else ++failed;
    };

    // Use a dedicated test directory.
    const fs::path testDirectory =
        fs::temp_directory_path() /
        "mini_database_storage_tests";

    fs::create_directories(testDirectory);

    const fs::path databaseFile =
        testDirectory / "database.bin";

    const fs::path invalidFile =
        testDirectory / "invalid.bin";

    const fs::path truncatedFile =
        testDirectory / "truncated.bin";

    const fs::path versionFile =
        testDirectory / "version.bin";

    const fs::path trailingFile =
        testDirectory / "trailing.bin";

    const fs::path missingFile =
        testDirectory / "missing.bin";

    for (const auto& entry :
         fs::directory_iterator(testDirectory)) {

        if (entry.is_regular_file()) {
            fs::remove(entry.path());
        }
    }

    db::Database original;
    engine::QueryExecutor executor(original);

    runSQL(
        executor,
        "CREATE TABLE employees ("
        "id INTEGER PRIMARY KEY, "
        "name TEXT NOT NULL, "
        "email TEXT UNIQUE, "
        "salary INTEGER);"
    );

    runSQL(
        executor,
        "INSERT INTO employees VALUES "
        "(1, 'Asad', 'asad@example.com', 5000);"
    );

    runSQL(
        executor,
        "INSERT INTO employees VALUES "
        "(2, 'Ali', NULL, 4000);"
    );

    runSQL(
        executor,
        "CREATE TABLE departments ("
        "id INTEGER PRIMARY KEY, "
        "title TEXT NOT NULL);"
    );

    runSQL(
        executor,
        "INSERT INTO departments VALUES "
        "(1, 'Engineering');"
    );

    // Save the complete original database.
    storage::BinaryStorage::save(
        original, databaseFile
    );

    // Test 1: File was created.
    check(
        fs::exists(databaseFile),
        "SAVE creates a database file"
    );

    // Test 2: File is not empty.
    check(
        fs::file_size(databaseFile) > 20,
        "SAVE writes binary content"
    );

    // Load into a fresh database object.
    db::Database restored;

    storage::BinaryStorage::load(
        restored, databaseFile
    );

    engine::QueryExecutor restoredExecutor(restored);

    // Test 3: All tables are preserved.
    check(
        restored.listTables().size() == 2 &&
        restored.hasTable("employees") &&
        restored.hasTable("departments"),
        "LOAD restores all table names"
    );

    // Test 4: Column schema is preserved.
    {
        const auto& columns =
            restored.getTable("employees").columns();

        check(
            columns.size() == 4 &&
            columns[0].name == "id" &&
            columns[1].name == "name" &&
            columns[2].name == "email" &&
            columns[3].name == "salary" &&
            columns[0].type ==
                db::ColumnType::Integer &&
            columns[1].type ==
                db::ColumnType::Text,
            "LOAD restores column schema"
        );
    }

    // Test 5: Constraints are preserved.
    {
        const auto& columns =
            restored.getTable("employees").columns();

        check(
            columns[0].primaryKey &&
            columns[1].notNull &&
            columns[2].unique,
            "LOAD restores database constraints"
        );
    }

    // Test 6: Integer and text values survive.
    {
        const auto rows = runSQL(
            restoredExecutor,
            "SELECT id, name, salary FROM employees "
            "ORDER BY id;"
        );

        check(
            rows.rows.size() == 2 &&
            get<int64_t>(rows.rows[0][0]) == 1 &&
            get<string>(rows.rows[0][1]) == "Asad" &&
            get<int64_t>(rows.rows[0][2]) == 5000,
            "LOAD restores typed row values"
        );
    }

    // Test 7: NULL remains a NULL value.
    {
        const auto rows = runSQL(
            restoredExecutor,
            "SELECT email FROM employees WHERE id = 2;"
        );

        check(
            rows.rows.size() == 1 &&
            holds_alternative<monostate>(
                rows.rows[0][0]
            ),
            "NULL survives serialization"
        );
    }

    // Test 8: Restored primary key is enforced.
    check(
        rejectsSQL(
            restoredExecutor,
            "INSERT INTO employees VALUES "
            "(1, 'John', 'john@example.com', 3000);"
        ),
        "Restored PRIMARY KEY is enforced"
    );

    // Test 9: Restored UNIQUE is enforced.
    check(
        rejectsSQL(
            restoredExecutor,
            "INSERT INTO employees VALUES "
            "(3, 'John', 'asad@example.com', 3000);"
        ),
        "Restored UNIQUE is enforced"
    );

    // Test 10: Restored NOT NULL is enforced.
    check(
        rejectsSQL(
            restoredExecutor,
            "INSERT INTO employees VALUES "
            "(3, NULL, 'john@example.com', 3000);"
        ),
        "Restored NOT NULL is enforced"
    );

    // Test 11: Queries work after restoration.
    {
        const auto rows = runSQL(
            restoredExecutor,
            "SELECT COUNT(*), SUM(salary) "
            "FROM employees;"
        );

        check(
            rows.rows.size() == 1 &&
            get<int64_t>(rows.rows[0][0]) == 2 &&
            get<int64_t>(rows.rows[0][1]) == 9000,
            "Aggregate queries work after LOAD"
        );
    }

    // Test 12: UPDATE works after restoration.
    {
        const auto result = runSQL(
            restoredExecutor,
            "UPDATE employees SET salary = 6000 "
            "WHERE id = 1;"
        );

        check(
            result.affectedRows == 1,
            "UPDATE works after LOAD"
        );
    }

    // Test 13: Saving again replaces old data.
    storage::BinaryStorage::save(
        restored, databaseFile
    );

    db::Database reloaded;

    storage::BinaryStorage::load(
        reloaded, databaseFile
    );

    check(
        get<int64_t>(
            reloaded.getTable("employees")
                .rows()[0][3]
        ) == 6000,
        "Second SAVE persists updated values"
    );

    // Test 14: Original in-memory database
    // remains independent of the restored copy.
    check(
        get<int64_t>(
            original.getTable("employees")
                .rows()[0][3]
        ) == 5000,
        "Restored database is independent"
    );

    // Test 15: Invalid magic header is rejected.
    {
        ofstream output(invalidFile, ios::binary);
        output << "NOT_A_DATABASE";
    }

    check(
        rejectsLoad(reloaded, invalidFile),
        "Reject invalid file header"
    );

    // Test 16: Truncated file is rejected.
    {
        ifstream input(databaseFile, ios::binary);
        ofstream output(truncatedFile, ios::binary);

        char bytes[10]{};
        input.read(bytes, sizeof(bytes));
        output.write(bytes, input.gcount());
    }

    check(
        rejectsLoad(reloaded, truncatedFile),
        "Reject truncated database file"
    );

    // Test 17: Unsupported format version.
    {
        ifstream input(databaseFile, ios::binary);

        vector<char> bytes(
            (istreambuf_iterator<char>(input)),
            istreambuf_iterator<char>()
        );

        // The four version bytes follow
        // the eight-byte magic header.
        bytes[8] = 99;
        bytes[9] = 0;
        bytes[10] = 0;
        bytes[11] = 0;

        ofstream output(versionFile, ios::binary);
        output.write(bytes.data(), bytes.size());
    }

    check(
        rejectsLoad(reloaded, versionFile),
        "Reject unsupported file version"
    );

    // Test 18: Unexpected trailing bytes.
    {
        fs::copy_file(
            databaseFile,
            trailingFile,
            fs::copy_options::overwrite_existing
        );

        ofstream output(trailingFile, ios::binary | ios::app);
        output.put('X');
    }

    check(
        rejectsLoad(reloaded, trailingFile),
        "Reject unexpected trailing bytes"
    );

    // Test 19: Missing file is rejected.
    check(
        rejectsLoad(reloaded, missingFile),
        "Reject missing database file"
    );

    // Test 20: Failed LOAD preserves existing data.
    {
        check(
            reloaded.hasTable("employees") &&
            reloaded.getTable("employees").rowCount() == 2 &&
            get<int64_t>(
                reloaded.getTable("employees")
                    .rows()[0][3]
            ) == 6000,
            "Failed LOAD preserves current database"
        );
    }

    // Test 21: Exact signed integer boundaries.
    {
        db::Database numeric;

        numeric.createTable(
            "numbers",
            {
                {"value", db::ColumnType::Integer}
            }
        );

        numeric.getTable("numbers").insert({
            numeric_limits<int64_t>::min()
        });

        numeric.getTable("numbers").insert({
            numeric_limits<int64_t>::max()
        });

        const fs::path numberFile =
            testDirectory / "numbers.bin";

        storage::BinaryStorage::save(
            numeric, numberFile
        );

        db::Database numbersRestored;

        storage::BinaryStorage::load(
            numbersRestored, numberFile
        );

        const auto& rows =
            numbersRestored.getTable("numbers").rows();

        check(
            rows.size() == 2 &&
            get<int64_t>(rows[0][0]) ==
                numeric_limits<int64_t>::min() &&
            get<int64_t>(rows[1][0]) ==
                numeric_limits<int64_t>::max(),
            "Signed 64-bit integer boundaries survive"
        );
    }

    // Test 22: Empty database round trip.
    {
        db::Database empty;
        const fs::path emptyFile =
            testDirectory / "empty.bin";

        storage::BinaryStorage::save(empty, emptyFile);
        storage::BinaryStorage::load(empty, emptyFile);

        check(
            empty.listTables().empty(),
            "Empty database round trip"
        );
    }

    // Test 23: Empty table is preserved.
    {
        db::Database emptyTable;

        emptyTable.createTable(
            "empty_table",
            {
                {"id", db::ColumnType::Integer}
            }
        );

        const fs::path emptyTableFile =
            testDirectory / "empty_table.bin";

        storage::BinaryStorage::save(
            emptyTable, emptyTableFile
        );

        db::Database result;

        storage::BinaryStorage::load(
            result, emptyTableFile
        );

        check(
            result.hasTable("empty_table") &&
            result.getTable("empty_table").rowCount() == 0,
            "Empty table schema survives"
        );
    }

    // Test 24: No staging files remain
    // after a successful replacement.
    check(
        !fs::exists(
            fs::path(databaseFile.string() + ".tmp")
        ) &&
        !fs::exists(
            fs::path(databaseFile.string() + ".bak")
        ),
        "Successful SAVE cleans staging files"
    );

    // Test 25: Reject saving to an empty path.
    {
        bool rejected = false;

        try {
            storage::BinaryStorage::save(
                original, fs::path{}
            );
        }
        catch (const exception&) {
            rejected = true;
        }

        check(
            rejected,
            "Reject empty SAVE path"
        );
    }

    cout << "\n===== PERSISTENCE TEST SUMMARY =====\n";
    cout << "Passed: " << passed << '\n';
    cout << "Failed: " << failed << '\n';

    // Remove files created by this test.
    fs::remove_all(testDirectory);

    return failed == 0 ? 0 : 1;
}
