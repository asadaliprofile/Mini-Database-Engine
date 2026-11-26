#include "db/Database.h"
#include "db/Table.h"
#include "engine/QueryExecutor.h"
#include "engine/QueryPlanner.h"
#include "engine/TransactionManager.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"
#include "storage/BinaryStorage.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fs = std::filesystem;

using Clock = std::chrono::steady_clock;
using Milliseconds = std::chrono::duration<double, std::milli>;

namespace {

volatile std::size_t resultSink = 0;

struct Measurement {
    std::string operation;
    std::size_t rows = 0;
    double medianMilliseconds = 0.0;
    int repetitions = 0;
};

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

sql::Statement parseSQL(const std::string& query) {
    sql::Lexer lexer(query);
    sql::Parser parser(lexer.tokenize());
    return parser.parse();
}

double measureMedian(
    const std::function<void()>& operation,
    int repetitions
) {
    std::vector<double> durations;
    durations.reserve(
        static_cast<std::size_t>(repetitions)
    );

    // Warm up the relevant execution path.
    operation();

    for (int i = 0; i < repetitions; ++i) {
        const auto start = Clock::now();

        operation();

        const auto finish = Clock::now();

        durations.push_back(
            std::chrono::duration_cast<Milliseconds>(
                finish - start
            ).count()
        );
    }

    std::sort(durations.begin(), durations.end());

    return durations[durations.size() / 2];
}

void printMeasurement(const Measurement& measurement) {
    std::cout
        << std::left << std::setw(25)
        << measurement.operation
        << " rows=" << std::setw(7)
        << measurement.rows
        << " median=" << std::fixed
        << std::setprecision(3)
        << measurement.medianMilliseconds
        << " ms\n";
}

void writeMeasurement(
    std::ofstream& output,
    const Measurement& measurement
) {
    output
        << measurement.operation << ','
        << measurement.rows << ','
        << std::fixed << std::setprecision(6)
        << measurement.medianMilliseconds << ','
        << measurement.repetitions << '\n';

    require(
        static_cast<bool>(output),
        "Failed to write benchmark CSV."
    );

    printMeasurement(measurement);
}

struct TemporaryDirectory {
    fs::path path;

    TemporaryDirectory() {
        const auto identifier =
            Clock::now().time_since_epoch().count();

        path = fs::temp_directory_path() /
            ("mini_database_benchmark_" +
             std::to_string(identifier));

        require(
            fs::create_directory(path),
            "Could not create benchmark directory."
        );
    }

    ~TemporaryDirectory() {
        std::error_code error;
        fs::remove_all(path, error);
    }

    TemporaryDirectory(const TemporaryDirectory&) = delete;
    TemporaryDirectory& operator=(
        const TemporaryDirectory&
    ) = delete;
};

std::vector<db::Column> employeeColumns() {
    return {
        {"id", db::ColumnType::Integer},
        {"department_id", db::ColumnType::Integer},
        {"amount", db::ColumnType::Integer},
        {"name", db::ColumnType::Text}
    };
}

db::Row makeEmployee(std::int64_t id) {
    return {
        id,
        (id % 25) + 1,
        1000 + (id % 100) * 11,
        std::string{"Employee"} + std::to_string(id)
    };
}

void populate(db::Database& database, std::size_t count) {
    database.createTable(
        "indexed_data", employeeColumns()
    );

    database.createTable(
        "scan_data", employeeColumns()
    );

    database.createTable(
        "departments",
        {
            {"id", db::ColumnType::Integer},
            {"title", db::ColumnType::Text}
        }
    );

    auto& indexed =
        database.getTable("indexed_data");

    auto& scanned =
        database.getTable("scan_data");

    for (std::size_t i = 1; i <= count; ++i) {
        const auto row = makeEmployee(
            static_cast<std::int64_t>(i)
        );

        indexed.insert(row);
        scanned.insert(row);
    }

    auto& departments =
        database.getTable("departments");

    for (std::int64_t id = 1; id <= 25; ++id) {
        departments.insert({
            id,
            std::string{"Department"} +
                std::to_string(id)
        });
    }

    // Only one table has an index. Both tables
    // otherwise contain identical records.
    indexed.createIndex("id");
}

void verifyWorkload(
    db::Database& database,
    std::size_t count,
    const fs::path& storagePath
) {
    engine::QueryExecutor executor(database);

    const auto target =
        static_cast<std::int64_t>(count - 7);

    const std::string value = std::to_string(target);

    auto indexed = parseSQL(
        "SELECT id, amount FROM indexed_data "
        "WHERE id = " + value + ";"
    );

    auto scanned = parseSQL(
        "SELECT id, amount FROM scan_data "
        "WHERE id = " + value + ";"
    );

    const auto indexedResult = executor.execute(indexed);
    const auto scannedResult = executor.execute(scanned);

    require(
        indexedResult.rows == scannedResult.rows &&
        indexedResult.rows.size() == 1,
        "Indexed and scanned equality results differ."
    );

    const auto plan = engine::QueryPlanner::choose(
        database.getTable("indexed_data"),
        std::get<sql::SelectStatement>(indexed)
    );

    require(
        plan.accessPath == engine::AccessPath::IndexLookup,
        "Equality query did not select its index."
    );

    const auto range = executor.execute(parseSQL(
        "SELECT id FROM indexed_data WHERE id >= " +
        std::to_string(count - 12) + ";"
    ));

    require(
        range.rows.size() == 13,
        "Indexed range returned an incorrect row count."
    );

    const auto joined = executor.execute(parseSQL(
        "SELECT indexed_data.id, departments.title "
        "FROM indexed_data INNER JOIN departments "
        "ON indexed_data.department_id = departments.id;"
    ));

    require(
        joined.rows.size() == count,
        "Hash JOIN returned an incorrect row count."
    );

    const auto grouped = executor.execute(parseSQL(
        "SELECT department_id, COUNT(*), SUM(amount) "
        "FROM indexed_data GROUP BY department_id;"
    ));

    require(
        grouped.rows.size() == 25,
        "GROUP BY returned an incorrect group count."
    );

    storage::BinaryStorage::save(
        database, storagePath
    );

    db::Database restored;

    storage::BinaryStorage::load(
        restored, storagePath
    );

    require(
        restored.getTable("indexed_data").rowCount()
            == count,
        "SAVE/LOAD did not preserve all records."
    );

    engine::TransactionManager transactions(database);

    transactions.begin();

    executor.execute(parseSQL(
        "UPDATE indexed_data SET amount = 9999 "
        "WHERE id = 1;"
    ));

    transactions.rollback();

    const auto unchanged = executor.execute(parseSQL(
        "SELECT amount FROM indexed_data WHERE id = 1;"
    ));

    require(
        unchanged.rows.size() == 1 &&
        std::get<std::int64_t>(
            unchanged.rows[0][0]
        ) == 1011,
        "ROLLBACK did not restore the original value."
    );
}

void runBenchmarks(
    std::size_t count,
    std::ofstream& output,
    const fs::path& storagePath,
    int repetitions
) {
    std::cout << "\nDataset: " << count << " rows\n";

    db::Database database;

    const double insertMs = measureMedian([&] {
        db::Table table(
            "insert_measurement",
            employeeColumns()
        );

        for (std::size_t i = 1; i <= count; ++i) {
            table.insert(makeEmployee(
                static_cast<std::int64_t>(i)
            ));
        }

        resultSink = table.rowCount();
    }, 5);

    writeMeasurement(output, {
        "INSERT", count, insertMs, 5
    });

    populate(database, count);

    auto& indexed =
        database.getTable("indexed_data");

    const double indexBuildMs = measureMedian([&] {
        db::Table table(
            "index_measurement",
            employeeColumns()
        );

        // Row copying is outside the timed section
        // in the primary workload below; this
        // lambda is timed in full, so report it as
        // index preparation plus construction.
        table.replaceRows(indexed.rows());
        table.createIndex("id");

        resultSink = table.indexedLookup(
            "id",
            static_cast<std::int64_t>(count / 2)
        )->size();
    }, 5);

    writeMeasurement(output, {
        "INDEX_BUILD_WITH_COPY",
        count, indexBuildMs, 5
    });

    engine::QueryExecutor executor(database);

    const std::string target =
        std::to_string(count - 7);

    const auto indexedEquality = parseSQL(
        "SELECT id, amount FROM indexed_data "
        "WHERE id = " + target + ";"
    );

    const auto scannedEquality = parseSQL(
        "SELECT id, amount FROM scan_data "
        "WHERE id = " + target + ";"
    );

    const auto indexedRange = parseSQL(
        "SELECT id FROM indexed_data WHERE id >= " +
        std::to_string(count - 12) + ";"
    );

    const auto scannedRange = parseSQL(
        "SELECT id FROM scan_data WHERE id >= " +
        std::to_string(count - 12) + ";"
    );

    const auto joinQuery = parseSQL(
        "SELECT indexed_data.id, departments.title "
        "FROM indexed_data INNER JOIN departments "
        "ON indexed_data.department_id = departments.id;"
    );

    const auto aggregateQuery = parseSQL(
        "SELECT department_id, COUNT(*), SUM(amount) "
        "FROM indexed_data GROUP BY department_id;"
    );

    auto measureQuery = [&](const std::string& name,
                            const sql::Statement& query,
                            int repeats) {
        const double elapsed = measureMedian([&] {
            const auto result = executor.execute(query);

            resultSink = result.rows.size();
        }, repeats);

        writeMeasurement(output, {
            name, count, elapsed, repeats
        });
    };

    measureQuery(
        "EQUALITY_INDEX",
        indexedEquality,
        repetitions
    );

    measureQuery(
        "EQUALITY_SCAN",
        scannedEquality,
        repetitions
    );

    measureQuery(
        "RANGE_INDEX",
        indexedRange,
        repetitions
    );

    measureQuery(
        "RANGE_SCAN",
        scannedRange,
        repetitions
    );

    measureQuery(
        "HASH_JOIN",
        joinQuery,
        5
    );

    measureQuery(
        "GROUP_BY",
        aggregateQuery,
        5
    );

    const double saveMs = measureMedian([&] {
        storage::BinaryStorage::save(
            database, storagePath
        );
    }, 5);

    writeMeasurement(output, {
        "SAVE", count, saveMs, 5
    });

    const double loadMs = measureMedian([&] {
        db::Database restored;

        storage::BinaryStorage::load(
            restored, storagePath
        );

        resultSink =
            restored.getTable("indexed_data").rowCount();
    }, 5);

    writeMeasurement(output, {
        "LOAD", count, loadMs, 5
    });

    engine::TransactionManager transactions(database);

    const double snapshotMs = measureMedian([&] {
        transactions.begin();
        transactions.rollback();
    }, 5);

    writeMeasurement(output, {
        "BEGIN_ROLLBACK", count, snapshotMs, 5
    });

    verifyWorkload(
        database, count, storagePath
    );
}

void runSmokeTests() {
    TemporaryDirectory temporary;

    db::Database database;
    populate(database, 100);

    engine::QueryExecutor executor(database);

    int passed = 0;

    auto check = [&](bool success,
                     const std::string& name) {
        if (!success) {
            throw std::runtime_error(
                "Smoke check failed: " + name
            );
        }

        ++passed;
        std::cout << "[PASS] " << name << '\n';
    };

    const auto& indexed =
        database.getTable("indexed_data");

    check(indexed.rowCount() == 100, "Generated rows");
    check(indexed.hasIndex("id"), "Created index");

    const auto matches =
        indexed.indexedLookup("id", std::int64_t{50});

    check(
        matches.has_value() &&
        matches->size() == 1,
        "Direct index lookup"
    );

    auto indexedQuery = parseSQL(
        "SELECT id FROM indexed_data WHERE id = 50;"
    );

    const auto plan = engine::QueryPlanner::choose(
        indexed,
        std::get<sql::SelectStatement>(indexedQuery)
    );

    check(
        plan.accessPath ==
            engine::AccessPath::IndexLookup,
        "Planner selects index"
    );

    const auto indexedResult =
        executor.execute(indexedQuery);

    const auto scannedResult = executor.execute(parseSQL(
        "SELECT id FROM scan_data WHERE id = 50;"
    ));

    check(
        indexedResult.rows == scannedResult.rows,
        "Indexed result equals scan result"
    );

    const auto range = executor.execute(parseSQL(
        "SELECT id FROM indexed_data WHERE id >= 95;"
    ));

    check(
        range.rows.size() == 6,
        "Range query"
    );

    const auto joined = executor.execute(parseSQL(
        "SELECT indexed_data.id, departments.title "
        "FROM indexed_data INNER JOIN departments "
        "ON indexed_data.department_id = departments.id;"
    ));

    check(
        joined.rows.size() == 100,
        "Hash JOIN"
    );

    const auto grouped = executor.execute(parseSQL(
        "SELECT department_id, COUNT(*) "
        "FROM indexed_data GROUP BY department_id;"
    ));

    check(
        grouped.rows.size() == 25,
        "GROUP BY"
    );

    const fs::path file =
        temporary.path / "smoke.db";

    storage::BinaryStorage::save(database, file);

    db::Database restored;
    storage::BinaryStorage::load(restored, file);

    check(
        restored.getTable("indexed_data").rowCount()
            == 100,
        "SAVE and LOAD"
    );

    engine::TransactionManager transactions(database);
    transactions.begin();
    transactions.rollback();

    check(
        !transactions.isActive() &&
        database.getTable("indexed_data").rowCount()
            == 100,
        "Transaction snapshot and rollback"
    );

    std::cout << "\nSmoke checks passed: "
              << passed << '\n';
}

} // namespace

int main(int argc, char* argv[]) {
    try {
        if (argc == 2 &&
            std::string(argv[1]) == "--smoke") {
            runSmokeTests();
            return 0;
        }

        if (argc != 2 ||
            std::string(argv[1]) != "--run") {
            std::cout
                << "Usage:\n"
                << "  benchmark_database --smoke\n"
                << "  benchmark_database --run\n";

            return 1;
        }

        TemporaryDirectory temporary;

        const fs::path outputPath =
            "benchmark_results.csv";

        std::ofstream output(
            outputPath,
            std::ios::trunc
        );

        require(
            static_cast<bool>(output),
            "Cannot create benchmark CSV."
        );

        output
            << "operation,rows,median_ms,repetitions\n";

        const std::vector<std::size_t> sizes = {
            1000, 5000, 10000
        };

        for (const std::size_t count : sizes) {
            runBenchmarks(
                count,
                output,
                temporary.path / "database.db",
                31
            );
        }

        output.close();

        require(
            static_cast<bool>(output),
            "Failed to finish benchmark CSV."
        );

        std::cout
            << "\nResults saved to: "
            << fs::absolute(outputPath).string()
            << '\n';

        return 0;
    }
    catch (const std::exception& error) {
        std::cerr
            << "Benchmark failed: "
            << error.what() << '\n';

        return 1;
    }
}
