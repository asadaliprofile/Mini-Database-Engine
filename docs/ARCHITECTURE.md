# Mini Database Engine — Architecture

## Overview

The Mini Database Engine is an educational relational
database implemented in C++17.

It separates SQL parsing, planning, execution, storage,
transaction management, and recovery into distinct components.

## Query Processing Pipeline

```text
SQL Input
   |
   v
Lexer
   |
   v
Parser
   |
   v
Abstract Syntax Tree
   |
   v
Query Planner
   |
   v
Query Executor
   |
   +----> Table Storage
   |
   +----> B+ Tree Indexes
   |
   +----> Hash Join
   |
   v
Query Result
```

The console also processes administrative commands
such as SAVE, LOAD, RECOVER, BEGIN, COMMIT, and ROLLBACK.

These commands are handled separately from ordinary
SQL statements.

## SQL Lexer

The lexer converts SQL text into tokens such as
identifiers, numbers, strings, and symbols.

This separates character-level processing from the
SQL grammar.

## SQL Parser

The parser converts tokens into a structured
abstract syntax tree (AST).

Each supported statement type has a representation
that can be processed by the query executor.

## Data Model

The storage layer contains Database, Table, Row,
Column, and Value abstractions.

A database owns named tables.

A table owns its schema, rows, constraints,
and active indexes.

Values are represented using std::variant.

The supported persisted data types are INTEGER,
TEXT, and NULL.

## Query Planning

The query planner examines SELECT predicates
and available indexes.

It can choose between a table scan and an
indexed access path.

Supported indexed predicates include equality
and integer range comparisons.

The planner uses a simple candidate-count
heuristic rather than a full cost model.

The query executor evaluates the complete WHERE
expression after retrieving candidate rows.

## B+ Tree Indexing

The B+ tree uses internal nodes to direct searches
and leaf nodes to store keys with row positions.

Leaf nodes are connected to support range scans.

The implementation supports:
- Node splitting during insertion
- Equality lookup
- Inclusive range lookup
- Duplicate keys
- Integer and text keys

Indexes are stored in memory.

Primary-key indexes are reconstructed when
a database is loaded.

Index rebuilding is used after table-row replacement.

## JOIN Execution

The engine supports INNER JOIN and LEFT JOIN.

Hash-based matching builds a hash table from
the right-hand table and probes it using the
left-hand join key.

Matching rows are combined into an intermediate
result for further processing.

## Aggregation

The executor supports COUNT, SUM, AVG, MIN,
MAX, GROUP BY, and HAVING.

Grouping and aggregate calculations are performed
over rows selected by the query.

## Transactions

Transactions use a full-database snapshot.

BEGIN creates a snapshot of the current database.

COMMIT retains modifications in the working database
and discards the snapshot.

ROLLBACK restores the snapshot, including active
index definitions and their contents.

Only one transaction is supported per session.

This approach is simple but requires copying
the database when a transaction begins.

## Binary Persistence

The engine serializes table schemas, constraints,
and rows into a custom binary format.

The current storage format includes a version
identifier and a 64-bit checksum.

The loader validates the file before replacing
the current in-memory database.

## Recovery

The recovery manager checks the main database file,
then a backup file, and then a temporary file.

Only valid files are accepted as recovery candidates.

When restoring from an alternative file, the engine
attempts to preserve an invalid main file separately.

Recovery remains best-effort.

The implementation does not guarantee durability
across arbitrary power failures or concurrent writers.

## Performance Testing

A dedicated benchmark executable measures query,
storage, index, and transaction operations.

Benchmarks are run in an optimized Release build
and export CSV results for analysis.

The benchmark executable also provides a lightweight
correctness smoke-test mode.

## Engineering Tradeoffs

The implementation prioritizes understandable
algorithms, clear ownership, testing, and correctness.

Several operations intentionally use straightforward
approaches that are less efficient than those in
production database engines.

Potential future work includes page-based storage,
write-ahead logging, incremental index maintenance,
and multi-session concurrency control.
