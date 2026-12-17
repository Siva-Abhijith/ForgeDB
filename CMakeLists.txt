
cmake_minimum_required(VERSION 3.20)

project(ForgeDB)

# Use C++17 throughout the project.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Enable CTest.
enable_testing()

# Main ForgeDB application.
add_executable(forgedb
    src/main.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)

target_include_directories(forgedb PRIVATE src)

# Existing storage and buffer pool tests.
add_executable(forgedb_tests
    tests/storage_tests.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)

target_include_directories(forgedb_tests PRIVATE src)

add_test(
    NAME storage_tests
    COMMAND forgedb_tests
)

# Multi-page table tests.
add_executable(table_tests
    tests/table_tests.cpp
    src/storage/disk_manager.cpp
)

target_include_directories(table_tests PRIVATE src)

add_test(
    NAME table_tests
    COMMAND table_tests
)

# Database and catalog integration tests.
add_executable(database_tests
    tests/database_tests.cpp
    src/storage/disk_manager.cpp
)

target_include_directories(database_tests PRIVATE src)

add_test(
    NAME database_tests
    COMMAND database_tests
)

# Tests for multiple independent tables.
add_executable(multi_table_tests
    tests/multi_table_tests.cpp
    src/storage/disk_manager.cpp
)

target_include_directories(multi_table_tests PRIVATE src)

add_test(
    NAME multi_table_tests
    COMMAND multi_table_tests
)

# SQL executor tests.
add_executable(executor_tests
    tests/executor_tests.cpp
    src/storage/disk_manager.cpp
)

target_include_directories(executor_tests PRIVATE src)

add_test(
    NAME executor_tests
    COMMAND executor_tests
)

# Persistent B+ tree index tests.
add_executable(b_plus_tree_tests
    tests/b_plus_tree_tests.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)

target_include_directories(b_plus_tree_tests PRIVATE src)

add_test(
    NAME b_plus_tree_tests
    COMMAND b_plus_tree_tests
)

# Tests for index page serialization and persistent page management.
add_executable(index_page_tests
    tests/index_page_tests.cpp
    src/storage/disk_manager.cpp
)

target_include_directories(index_page_tests PRIVATE src)

add_test(
    NAME index_page_tests
    COMMAND index_page_tests
)

# Tests for persistent index metadata.
add_executable(index_metadata_tests
    tests/index_metadata_tests.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)

target_include_directories(index_metadata_tests PRIVATE src)

add_test(
    NAME index_metadata_tests
    COMMAND index_metadata_tests
)

# Tests for persistent table schemas and catalog metadata.
add_executable(schema_catalog_tests
    tests/schema_catalog_tests.cpp
)

target_include_directories(schema_catalog_tests PRIVATE src)

add_test(
    NAME schema_catalog_tests
    COMMAND schema_catalog_tests
)
