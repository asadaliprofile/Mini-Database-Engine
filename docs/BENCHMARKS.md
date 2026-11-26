# Performance Benchmarks

## Benchmark Environment

Fill in the following information after running the
benchmark executable:

| Property | Value |
|---|---|
| Operating system | To be recorded |
| Processor | To be recorded |
| Compiler | To be recorded |
| C++ standard | C++17 |
| Build configuration | Release |
| Benchmark repetitions | See CSV output |

## Methodology

The benchmark executable generates synthetic data
and measures database operations using
std::chrono::steady_clock.

Results are reported in milliseconds using the
median of repeated measurements.

The evaluated dataset sizes are:

- 1,000 records
- 5,000 records
- 10,000 records

SQL statements are parsed before the timed SELECT
workloads.

The indexed and unindexed equality benchmarks
use tables containing identical data.

## Results

Measured values will be added from
benchmark_results.csv after verification.

## Equality Lookup Comparison

For each dataset size, calculate:

Speedup = Sequential Scan Time / Indexed Query Time

A ratio greater than 1 means the indexed query
was faster in that measured workload.

## Limitations

The benchmarks represent the performance of this
specific implementation and test environment.

They do not establish performance relative to
production systems such as PostgreSQL or SQLite.

Benchmark timings can be influenced by memory
allocation, cache effects, compiler optimization,
and operating-system scheduling.

## Reproduction

Configure and build in Release mode:

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release
cmake --build build-release --config Release --parallel
```

Run the benchmark executable with --run to generate
benchmark_results.csv.

The CSV contains operation names, dataset sizes,
median execution times, and repetition counts.
