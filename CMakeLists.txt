cmake_minimum_required(VERSION 3.20)

project(ForgeDB)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

# Shared storage and transaction sources.
set(FORGEDB_STORAGE_SOURCES
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
    src/storage/recovery_manager.cpp
    src/transaction/transaction.cpp
    src/transaction/transaction_manager.cpp
)

# Table tests.
add_executable(table_tests
    tests/table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(table_tests PRIVATE src)
add_test(NAME table_tests COMMAND table_tests)

# Database and catalog integration tests.
add_executable(database_tests
    tests/database_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(database_tests PRIVATE src)
add_test(NAME database_tests COMMAND database_tests)

# Multiple independent tables.
add_executable(multi_table_tests
    tests/multi_table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(multi_table_tests PRIVATE src)
add_test(NAME multi_table_tests COMMAND multi_table_tests)

# SQL executor tests.
add_executable(executor_tests
    tests/executor_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(executor_tests PRIVATE src)
add_test(NAME executor_tests COMMAND executor_tests)

# Persistent B+ tree tests.
add_executable(b_plus_tree_tests
    tests/b_plus_tree_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(b_plus_tree_tests PRIVATE src)
add_test(NAME b_plus_tree_tests COMMAND b_plus_tree_tests)

# Index page serialization tests.
add_executable(index_page_tests
    tests/index_page_tests.cpp
    src/storage/disk_manager.cpp
)
target_include_directories(index_page_tests PRIVATE src)
add_test(NAME index_page_tests COMMAND index_page_tests)

# Database file header tests.
add_executable(database_file_header_tests
    tests/database_file_header_tests.cpp
    src/storage/disk_manager.cpp
)
target_include_directories(database_file_header_tests PRIVATE src)
add_test(NAME database_file_header_tests COMMAND database_file_header_tests)

# WAL record tests.
add_executable(wal_record_tests
    tests/wal_record_tests.cpp
    src/storage/wal_record.cpp
)
target_include_directories(wal_record_tests PRIVATE src)
add_test(NAME wal_record_tests COMMAND wal_record_tests)

# WAL manager tests.
add_executable(wal_manager_tests
    tests/wal_manager_tests.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
)
target_include_directories(wal_manager_tests PRIVATE src)
add_test(NAME wal_manager_tests COMMAND wal_manager_tests)

# Buffer pool WAL ordering tests.
add_executable(buffer_pool_manager_wal_tests
    tests/buffer_pool_manager_wal_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(buffer_pool_manager_wal_tests PRIVATE src)
add_test(NAME buffer_pool_manager_wal_tests
    COMMAND buffer_pool_manager_wal_tests)

# Index metadata tests.
add_executable(index_metadata_tests
    tests/index_metadata_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(index_metadata_tests PRIVATE src)
add_test(NAME index_metadata_tests COMMAND index_metadata_tests)

# Schema and catalog tests.
add_executable(schema_catalog_tests
    tests/schema_catalog_tests.cpp
)
target_include_directories(schema_catalog_tests PRIVATE src)
add_test(NAME schema_catalog_tests COMMAND schema_catalog_tests)

# Record codec tests.
add_executable(record_codec_tests
    tests/record_codec_tests.cpp
)
target_include_directories(record_codec_tests PRIVATE src)
add_test(NAME record_codec_tests COMMAND record_codec_tests)

# Slotted page tests.
add_executable(slotted_page_tests
    tests/slotted_page_tests.cpp
)
target_include_directories(slotted_page_tests PRIVATE src)
add_test(NAME slotted_page_tests COMMAND slotted_page_tests)

# Persistent slotted page manager tests.
add_executable(slotted_page_manager_tests
    tests/slotted_page_manager_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(slotted_page_manager_tests PRIVATE src)
add_test(NAME slotted_page_manager_tests COMMAND slotted_page_manager_tests)

# Typed table tests.
add_executable(typed_table_tests
    tests/typed_table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(typed_table_tests PRIVATE src)
add_test(NAME typed_table_tests COMMAND typed_table_tests)

# Indexed table tests.
add_executable(indexed_table_tests
    tests/indexed_table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(indexed_table_tests PRIVATE src)
add_test(NAME indexed_table_tests COMMAND indexed_table_tests)

# Benchmark tests.
add_executable(benchmark_tests
    tests/benchmark_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(benchmark_tests PRIVATE src)

# TCP server.
add_executable(forgedb_server
    src/server_main.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(forgedb_server PRIVATE src)

# TCP server protocol integration tests.
add_executable(tcp_server_tests
    tests/tcp_server_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(tcp_server_tests PRIVATE src)
add_test(NAME tcp_server_tests COMMAND tcp_server_tests)

# Index lookup benchmark.
add_executable(index_lookup_benchmark
    tests/index_lookup_benchmark.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(index_lookup_benchmark PRIVATE src)

# Transaction manager tests.
add_executable(transaction_manager_tests
    tests/transaction_manager_tests.cpp
    src/transaction/transaction.cpp
    src/transaction/transaction_manager.cpp
    src/storage/buffer_pool_manager.cpp
    src/storage/disk_manager.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
)
target_include_directories(transaction_manager_tests PRIVATE src)
add_test(NAME transaction_manager_tests COMMAND transaction_manager_tests)

# Crash recovery tests.
add_executable(recovery_manager_tests
    tests/recovery_manager_tests.cpp
    src/storage/recovery_manager.cpp
    src/storage/disk_manager.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
)
target_include_directories(recovery_manager_tests PRIVATE src)
add_test(NAME recovery_manager_tests COMMAND recovery_manager_tests)

# Page ID reservation and restart persistence tests.
add_executable(page_allocator_tests
    tests/page_allocator_tests.cpp
    src/storage/disk_manager.cpp
)
target_include_directories(page_allocator_tests PRIVATE src)
add_test(NAME page_allocator_tests COMMAND page_allocator_tests)


# Lexer tests.
add_executable(lexer_tests tests/lexer_tests.cpp)
target_include_directories(lexer_tests PRIVATE src)
add_test(NAME lexer_tests COMMAND lexer_tests)

# SQL parser tests.
add_executable(parser_tests tests/parser_tests.cpp)
target_include_directories(parser_tests PRIVATE src)
add_test(NAME parser_tests COMMAND parser_tests)

# Core page and buffer-pool storage tests.
add_executable(storage_tests
    tests/storage_tests.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)
target_include_directories(storage_tests PRIVATE src)
add_test(NAME storage_tests COMMAND storage_tests)

# Interactive command-line SQL client.
add_executable(forgedb_cli
    src/main.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(forgedb_cli PRIVATE src)

# Python client integration tests. The runner starts and stops an isolated
# ForgeDB server so CTest does not depend on a manually running server.
find_package(Python3 COMPONENTS Interpreter QUIET)

if(Python3_Interpreter_FOUND)
    set(FORGEDB_PYTHON_TEST_DIR "${CMAKE_BINARY_DIR}/python_integration_runtime")
    file(MAKE_DIRECTORY "${FORGEDB_PYTHON_TEST_DIR}")

    add_test(
        NAME python_client_integration_tests
        COMMAND
            "${Python3_EXECUTABLE}"
            "${CMAKE_SOURCE_DIR}/python/run_integration_tests.py"
            "$<TARGET_FILE:forgedb_server>"
            "${CMAKE_SOURCE_DIR}/python"
            "${FORGEDB_PYTHON_TEST_DIR}"
    )
    set_tests_properties(
        python_client_integration_tests
        PROPERTIES
            WORKING_DIRECTORY "${FORGEDB_PYTHON_TEST_DIR}"
            TIMEOUT 90
    )
else()
    message(WARNING
        "Python 3 interpreter not found: Python client integration tests will not be registered."
    )
endif()