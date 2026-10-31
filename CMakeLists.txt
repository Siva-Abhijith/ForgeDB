
cmake_minimum_required(VERSION 3.20)

project(ForgeDB)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()

add_executable(forgedb
    src/main.cpp
    src/storage/disk_manager.cpp
    src/storage/buffer_pool_manager.cpp
)

target_include_directories(forgedb PRIVATE src)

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
