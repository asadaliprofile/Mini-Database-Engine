# Mini Database Engine

A lightweight relational database engine implemented from scratch in
**C++17**, featuring SQL parsing, query execution, B+ tree indexing,
hash joins, transactions, binary persistence, and database recovery.

The project demonstrates core database internals, data structures,
query processing, memory management, and systems programming.

## Features

### SQL Processing

- CREATE TABLE and INSERT
- SELECT with column projection
- UPDATE and DELETE
- WHERE filtering with comparison operators
- AND / OR expressions
- DISTINCT, ORDER BY, and LIMIT
- INNER JOIN and LEFT JOIN
- COUNT, SUM, AVG, MIN, and MAX
- GROUP BY and HAVING
- NULL values
- PRIMARY KEY, UNIQUE, and NOT NULL constraints

### Indexing and Query Optimization

- In-memory B+ tree indexes
- Automatic primary-key indexing
- Equality and integer range lookups
- Query planning with indexed and sequential access paths
- Hash-based join execution
- EXPLAIN command for inspecting query strategies

### Transactions

- BEGIN
- COMMIT
- ROLLBACK
- Snapshot-based in-memory transaction management
- Restoration of table data and active indexes

### Storage and Recovery

- Custom binary database file format
- SAVE and LOAD commands
- Versioned storage format
- Checksums for accidental corruption detection
- Recovery from valid backup or temporary files
- Backward-compatible reading of older database files

### Quality and Performance

- CMake-based C++17 build
- Automated tests through CTest
- Release-mode benchmarks
- CSV performance reporting
- GitHub Actions continuous integration

## Technology Stack

| Technology | Purpose |
|---|---|
| C++17 | Database implementation |
| Standard Template Library | Containers and algorithms |
| std::unique_ptr | B+ tree node ownership |
| std::variant | SQL value representation |
| std::filesystem | Persistence and recovery |
| std::chrono | Performance benchmarking |
| CMake | Build configuration |
| CTest | Automated testing |
| GitHub Actions | Continuous integration |

No external database server is required.

## Project Architecture

The system contains several major components:

1. SQL lexer and parser
2. Abstract syntax tree
3. Query planner
4. Query executor
5. Relational table storage
6. B+ tree index
7. Transaction manager
8. Binary storage and recovery
9. Automated tests and benchmarks

See [Architecture Documentation](docs/ARCHITECTURE.md)
for details.

## Build Instructions

### Requirements

- A C++17-compatible compiler
- CMake
- A supported native build tool

The project is developed on Windows using GCC through MSYS2,
CMake, PowerShell, and Visual Studio Code.

### Configure

From the repository root:

```bash
cmake -S . -B build
```

### Build

```bash
cmake --build build --config Release --parallel
```

### Run

The executable is named `mini_database`.

On a Windows build using MinGW:

```powershell
.\build\mini_database.exe
```

With a multi-configuration generator such as Visual Studio,
the executable may be inside `build\Release`.

On Linux, run the corresponding executable from the build directory.

## SQL Examples

### Create a table

```sql
CREATE TABLE employees (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL,
    salary INTEGER
);
```

### Insert records

```sql
INSERT INTO employees VALUES (1, 'Asad', 5000);
INSERT INTO employees VALUES (2, 'Ali', 4000);
INSERT INTO employees VALUES (3, 'Sara', 6000);
```

### Query records

```sql
SELECT * FROM employees;
```

```sql
SELECT name, salary
FROM employees
WHERE salary >= 5000
ORDER BY salary DESC;
```

### Update and delete

```sql
UPDATE employees
SET salary = 7000
WHERE id = 1;
```

```sql
DELETE FROM employees WHERE id = 2;
```

### Aggregation

```sql
SELECT COUNT(*), MAX(salary)
FROM employees;
```

### Transactions

The interactive console supports:

```sql
BEGIN;
UPDATE employees SET salary = 8000 WHERE id = 1;
COMMIT;
```

Or:

```sql
BEGIN;
UPDATE employees SET salary = 9000 WHERE id = 1;
ROLLBACK;
```

### Query Planning

Inspect the selected access strategy:

```sql
EXPLAIN SELECT * FROM employees WHERE id = 1;
```

An indexed primary-key predicate can produce an INDEX LOOKUP plan.

### Persistence

Save the database:

```text
SAVE data/employees.db
```

Load a previously saved database:

```text
LOAD data/employees.db
```

Recover from a valid main, backup, or temporary file:

```text
RECOVER data/employees.db
```

SAVE, LOAD, and RECOVER are interactive console commands,
not general SQL statements.

## Testing

Configure and build the project, then run:

```bash
ctest --test-dir build --build-config Release --output-on-failure
```

The automated test suites cover database operations, parsing,
query execution, JOINs, aggregation, constraints, storage,
indexing, query planning, transactions, recovery, and
benchmark smoke checks.

## Benchmarking

See [Performance Results](docs/BENCHMARKS.md)
for the methodology and measured execution times.

Build the project in Release mode:

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release --parallel
```

Run the benchmark executable:

```bash
./build-release/benchmark_database --run
```

On Windows with MinGW:

```powershell
.\build-release\benchmark_database.exe --run
```

Results are exported to `benchmark_results.csv`.

The benchmarks measure:

- INSERT performance
- B+ tree construction
- Indexed versus sequential query execution
- Range filtering
- Hash JOIN
- GROUP BY
- SAVE and LOAD
- Transaction snapshot overhead

Timing results depend on the compiler, build configuration,
hardware, workload, and operating system.

## Design Limitations

This project is an educational single-process database engine,
not a production database management system.

Current limitations include:

- Transactions are single-session and snapshot-based.
- COMMIT does not automatically persist changes to disk.
- The engine does not provide multi-user transaction isolation.
- Secondary indexes are created through the C++ API rather
  than general CREATE INDEX SQL syntax.
- Some query operations use materialized intermediate results.
- UPDATE and DELETE may rebuild active indexes.
- Recovery is best-effort and does not provide a full
  write-ahead-log durability guarantee.
- The supported SQL dialect is intentionally limited.

## Future Improvements

- SQL CREATE INDEX and DROP INDEX support
- Incremental B+ tree deletion and index updates
- More advanced cost-based query optimization
- Stable row identifiers and page-oriented storage
- Write-ahead logging
- Multi-session concurrency control
- Prepared statements and richer SQL syntax

## Project Purpose

This project was developed to explore how relational database
systems work internally, with a focus on C++ programming,
data structures, algorithms, correctness, and performance.

## License

This project is licensed under the MIT License.
See the [LICENSE](LICENSE) file for details.

## 🤝 Connect With Me

I'm always interested in learning new technologies, discussing software engineering, and connecting with fellow developers.

Feel free to explore my projects or reach out!

- **GitHub:** [asadaliprofile](https://github.com/asadaliprofile)
- **LinkedIn:** [asadaliprofile](https://www.linkedin.com/in/asadaliprofile/)

If you found this project interesting, feel free to ⭐ the repository!

---

*Built with C++, curiosity, and a commitment to continuous learning.*