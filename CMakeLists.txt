cmake_minimum_required(VERSION 3.16)

project(MiniDatabaseEngine
    VERSION 0.1.0
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(database_core
    src/db/Table.cpp
    src/db/Database.cpp
    src/db/BPlusTree.cpp
    src/sql/Lexer.cpp
    src/sql/Parser.cpp
    src/engine/QueryExecutor.cpp
    src/engine/QueryPlanner.cpp
    src/engine/TransactionManager.cpp
    src/storage/BinaryStorage.cpp
    src/storage/RecoveryManager.cpp
)

target_include_directories(database_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
)

add_executable(mini_database
    src/main.cpp
)

target_link_libraries(mini_database
    PRIVATE database_core
)

enable_testing()

add_executable(database_tests
    tests/test_database.cpp
)

target_link_libraries(database_tests
    PRIVATE database_core
)

add_test(
    NAME DatabaseCoreTests
    COMMAND database_tests
)


add_executable(sql_parser_tests
    tests/test_sql_parser.cpp
)

target_link_libraries(sql_parser_tests
    PRIVATE database_core
)

add_test(
    NAME SQLParserTests
    COMMAND sql_parser_tests
)


# SQL query execution tests
add_executable(query_executor_tests
    tests/test_query_executor.cpp
)

target_link_libraries(query_executor_tests
    PRIVATE database_core
)

add_test(
    NAME QueryExecutorTests
    COMMAND query_executor_tests
)


# UPDATE and DELETE regression tests
add_executable(update_delete_tests
    tests/test_update_delete.cpp
)

target_link_libraries(update_delete_tests
    PRIVATE database_core
)

add_test(
    NAME UpdateDeleteTests
    COMMAND update_delete_tests
)


# Advanced SELECT query tests
add_executable(advanced_select_tests
    tests/test_advanced_select.cpp
)

target_link_libraries(advanced_select_tests
    PRIVATE database_core
)

add_test(
    NAME AdvancedSelectTests
    COMMAND advanced_select_tests
)

# INNER JOIN and LEFT JOIN tests
add_executable(join_tests
    tests/test_joins.cpp
)

target_link_libraries(join_tests
    PRIVATE database_core
)

add_test(
    NAME JoinTests
    COMMAND join_tests
)

# Aggregate query tests
add_executable(aggregation_tests
    tests/test_aggregation.cpp
)

target_link_libraries(aggregation_tests
    PRIVATE database_core
)

add_test(
    NAME AggregationTests
    COMMAND aggregation_tests
)

# Database constraint tests
add_executable(constraint_tests
    tests/test_constraints.cpp
)

target_link_libraries(constraint_tests
    PRIVATE database_core
)

add_test(
    NAME ConstraintTests
    COMMAND constraint_tests
)

# Binary database persistence tests
add_executable(persistence_tests
    tests/test_persistence.cpp
)

target_link_libraries(persistence_tests
    PRIVATE database_core
)

add_test(
    NAME PersistenceTests
    COMMAND persistence_tests
)

# B+ tree index tests
add_executable(bplus_tree_tests
    tests/test_bplus_tree.cpp
)

target_link_libraries(bplus_tree_tests
    PRIVATE database_core
)

add_test(
    NAME BPlusTreeTests
    COMMAND bplus_tree_tests
)

# Query planning and optimization tests
add_executable(query_planner_tests
    tests/test_query_planner.cpp
)

target_link_libraries(query_planner_tests
    PRIVATE database_core
)

add_test(
    NAME QueryPlannerTests
    COMMAND query_planner_tests
)


# Transaction management tests
add_executable(transaction_tests
    tests/test_transactions.cpp
)

target_link_libraries(transaction_tests
    PRIVATE database_core
)

add_test(
    NAME TransactionTests
    COMMAND transaction_tests
)

# Database recovery and integrity tests
add_executable(recovery_tests
    tests/test_recovery.cpp
)

target_link_libraries(recovery_tests
    PRIVATE database_core
)

add_test(
    NAME RecoveryTests
    COMMAND recovery_tests
)

# Database performance benchmarks
add_executable(benchmark_database
    benchmarks/benchmark_database.cpp
)

target_link_libraries(benchmark_database
    PRIVATE database_core
)

# Only the lightweight correctness checks run in CTest.
add_test(
    NAME BenchmarkSmokeTests
    COMMAND benchmark_database --smoke
)


if(MSVC)
    target_compile_options(database_core
        PRIVATE /W4
    )
    target_compile_options(mini_database
        PRIVATE /W4
    )
    target_compile_options(database_tests
        PRIVATE /W4
    )

    target_compile_options(sql_parser_tests 
        PRIVATE /W4
    )

    target_compile_options(
        query_executor_tests
        PRIVATE /W4
    )

    target_compile_options(
        update_delete_tests
        PRIVATE /W4
    )
    target_compile_options(
        advanced_select_tests
        PRIVATE /W4
    )

    target_compile_options(
        join_tests 
        PRIVATE /W4
    )

    target_compile_options(
        aggregation_tests PRIVATE /W4
    )
    
    target_compile_options(
        constraint_tests PRIVATE /W4
    )
    target_compile_options(
        persistence_tests PRIVATE /W4
    )
 
    target_compile_options(
        bplus_tree_tests PRIVATE /W4
    )

    target_compile_options(
        query_planner_tests PRIVATE /W4
    )
 
    target_compile_options(
        transaction_tests PRIVATE /W4
    )

    target_compile_options(
        recovery_tests PRIVATE /W4
    )

    target_compile_options(
        benchmark_database PRIVATE /W4
    )

else()
    target_compile_options(database_core
        PRIVATE -Wall -Wextra -Wpedantic
    )
    target_compile_options(mini_database
        PRIVATE -Wall -Wextra -Wpedantic
    )
    target_compile_options(database_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        sql_parser_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        query_executor_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        update_delete_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        advanced_select_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        join_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        aggregation_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        constraint_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )
 
    target_compile_options(
        persistence_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        bplus_tree_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        query_planner_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        transaction_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        recovery_tests
        PRIVATE -Wall -Wextra -Wpedantic
    )

    target_compile_options(
        benchmark_database
        PRIVATE -Wall -Wextra -Wpedantic
    )
endif()
