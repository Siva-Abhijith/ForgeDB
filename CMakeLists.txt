
cmake_minimum_required(VERSION 3.20)

project(ForgeDB)

# Use C++17 throughout the project.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Enable CTest.
enable_testing()

# Shared storage sources.
# Every target using BufferPoolManager must also link the WAL implementation.
set(FORGEDB_STORAGE_SOURCES
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
    src/storage/recovery_manager.cpp
)

# Main ForgeDB application.
add_executable(forgedb
    src/main.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(forgedb PRIVATE src)

# Existing storage and buffer pool tests.
add_executable(forgedb_tests
    tests/storage_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(forgedb_tests PRIVATE src)
add_test(NAME storage_tests COMMAND forgedb_tests)

# Multi-page table tests.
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

# Tests for multiple independent tables.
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

# Persistent B+ tree index tests.
add_executable(b_plus_tree_tests
    tests/b_plus_tree_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(b_plus_tree_tests PRIVATE src)
add_test(NAME b_plus_tree_tests COMMAND b_plus_tree_tests)

# Tests for index page serialization and persistent page management.
add_executable(index_page_tests
    tests/index_page_tests.cpp
    src/storage/disk_manager.cpp
)
target_include_directories(index_page_tests PRIVATE src)
add_test(NAME index_page_tests COMMAND index_page_tests)

# Tests for the versioned database file header.
add_executable(database_file_header_tests
    tests/database_file_header_tests.cpp
    src/storage/disk_manager.cpp
)
target_include_directories(database_file_header_tests PRIVATE src)
add_test(NAME database_file_header_tests COMMAND database_file_header_tests)

# Tests for WAL record serialization and validation.
add_executable(wal_record_tests
    tests/wal_record_tests.cpp
    src/storage/wal_record.cpp
)
target_include_directories(wal_record_tests PRIVATE src)
add_test(NAME wal_record_tests COMMAND wal_record_tests)

# Tests for persistent WAL management.
add_executable(wal_manager_tests
    tests/wal_manager_tests.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
)
target_include_directories(wal_manager_tests PRIVATE src)
add_test(NAME wal_manager_tests COMMAND wal_manager_tests)

# Tests WAL ordering in the buffer pool.
add_executable(buffer_pool_manager_wal_tests
    tests/buffer_pool_manager_wal_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)

target_include_directories(buffer_pool_manager_wal_tests PRIVATE src)

add_test(
    NAME buffer_pool_manager_wal_tests
    COMMAND buffer_pool_manager_wal_tests
)

# Tests for persistent index metadata.
add_executable(index_metadata_tests
    tests/index_metadata_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(index_metadata_tests PRIVATE src)
add_test(NAME index_metadata_tests COMMAND index_metadata_tests)

# Tests for persistent table schemas and catalog metadata.
add_executable(schema_catalog_tests
    tests/schema_catalog_tests.cpp
)
target_include_directories(schema_catalog_tests PRIVATE src)
add_test(NAME schema_catalog_tests COMMAND schema_catalog_tests)

# Tests typed record encoding and decoding.
add_executable(record_codec_tests
    tests/record_codec_tests.cpp
)
target_include_directories(record_codec_tests PRIVATE src)
add_test(NAME record_codec_tests COMMAND record_codec_tests)

# Tests variable-length slotted page storage.
add_executable(slotted_page_tests
    tests/slotted_page_tests.cpp
)
target_include_directories(slotted_page_tests PRIVATE src)
add_test(NAME slotted_page_tests COMMAND slotted_page_tests)

# Tests persistent slotted-page storage.
add_executable(slotted_page_manager_tests
    tests/slotted_page_manager_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(slotted_page_manager_tests PRIVATE src)
add_test(NAME slotted_page_manager_tests COMMAND slotted_page_manager_tests)

# Tests typed table storage.
add_executable(typed_table_tests
    tests/typed_table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(typed_table_tests PRIVATE src)
add_test(NAME typed_table_tests COMMAND typed_table_tests)

# Tests typed table storage with persistent primary-key indexing.
add_executable(indexed_table_tests
    tests/indexed_table_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(indexed_table_tests PRIVATE src)
add_test(NAME indexed_table_tests COMMAND indexed_table_tests)

# Benchmark indexed lookup against full-table scanning.
add_executable(benchmark_tests
    tests/benchmark_tests.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(benchmark_tests PRIVATE src)

# TCP server executable.
add_executable(forgedb_server
    src/server_main.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(forgedb_server PRIVATE src)

# Index lookup benchmark.
add_executable(index_lookup_benchmark
    tests/index_lookup_benchmark.cpp
    ${FORGEDB_STORAGE_SOURCES}
)
target_include_directories(index_lookup_benchmark PRIVATE src)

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

# Tests crash recovery and WAL replay.
add_executable(recovery_manager_tests
    tests/recovery_manager_tests.cpp
    src/storage/recovery_manager.cpp
    src/storage/disk_manager.cpp
    src/storage/wal_manager.cpp
    src/storage/wal_record.cpp
)

target_include_directories(recovery_manager_tests PRIVATE src)

add_test(
    NAME recovery_manager_tests
    COMMAND recovery_manager_tests
)