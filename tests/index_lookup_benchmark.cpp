#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <variant>

#include "storage/database.h"
#include "storage/indexed_table.h"

using namespace std;
using namespace std::chrono;

int main() {
    const string databaseFile = "index_lookup_benchmark.db";
    const string catalogFile = "index_lookup_benchmark_catalog.db";
    const string counterFile = "index_lookup_benchmark_counter.db";

    // Remove files from previous benchmark runs.
    filesystem::remove(databaseFile);
    filesystem::remove(catalogFile);
    filesystem::remove(counterFile);

    constexpr int RECORD_COUNT = 1000;
    constexpr int LOOKUP_COUNT = 200;

    try {
        // Create a database with a larger buffer pool for profiling.
        Database database(databaseFile, catalogFile, 64);

        // Define the typed table schema.
        TableSchema schema;

        schema.columns = {
            {"id", ColumnType::INT64, true},
            {"query", ColumnType::TEXT, false},
            {"answer", ColumnType::TEXT, false}
        };

        // Allocate and initialize the first table data page.
        uint32_t firstPageId =
            database.getPageAllocator().allocatePage();

        if (!database.getSlottedPageManager().createPage(firstPageId)) {
            throw runtime_error("Could not initialize benchmark page");
        }

        // Register the table and its schema in the catalog.
        TableInfo tableInfo;
        tableInfo.name = "profile";
        tableInfo.pageIds.push_back(firstPageId);
        tableInfo.schema = schema;

        if (!database.getCatalog().createTable(tableInfo)) {
            throw runtime_error("Could not create benchmark table");
        }

        // Open the typed table using the actual ForgeDB constructor.
        Table table(
            database.getDiskManager(),
            database.getCatalog(),
            database.getPageAllocator(),
            database.getSlottedPageManager(),
            "profile",
            counterFile
        );

        // Open or create the persistent primary-key index.
        IndexedTable indexedTable(
            table,
            database.getCatalog(),
            database.getPageAllocator(),
            database.getBufferPoolManager(),
            1
        );

        string error;

        // Insert benchmark records.
        cout << "Inserting " << RECORD_COUNT << " records...\n";

        auto insertStart = steady_clock::now();

        for (int i = 0; i < RECORD_COUNT; i++) {
            int64_t key = i + 1;

            Row row = {
                key,
                string("query-") + to_string(i),
                string("answer-") + to_string(i)
            };

            if (!indexedTable.insert(key, row, error)) {
                throw runtime_error("Insert failed: " + error);
            }
        }

        auto insertEnd = steady_clock::now();

        double insertTime = duration<double, milli>(
            insertEnd - insertStart
        ).count();

        // Flush database and index pages before lookup measurement.
        indexedTable.flush();
        database.flushAll();

        // Warm up the buffer pool and index.
        Row result;

        for (int i = 1; i <= 20; i++) {
            if (!indexedTable.search(i, result, error)) {
                throw runtime_error("Warm-up lookup failed: " + error);
            }
        }

        // Measure direct indexed lookups.
        uint64_t checksum = 0;

        auto lookupStart = steady_clock::now();

        for (int i = 0; i < LOOKUP_COUNT; i++) {
            int64_t key = (i * 37) % RECORD_COUNT + 1;

            if (!indexedTable.search(key, result, error)) {
                throw runtime_error("Lookup failed: " + error);
            }

            // Verify the returned primary key.
            if (get<int64_t>(result[0]) != key) {
                throw runtime_error("Incorrect lookup result");
            }

            checksum += static_cast<uint64_t>(key);
        }

        auto lookupEnd = steady_clock::now();

        double lookupTime = duration<double, milli>(
            lookupEnd - lookupStart
        ).count();

        cout << "\nDirect IndexedTable Benchmark\n";
        cout << "--------------------------------\n";
        cout << "Records: " << RECORD_COUNT << '\n';
        cout << "Lookups: " << LOOKUP_COUNT << '\n';
        cout << "Insertion time: " << insertTime << " ms\n";
        cout << "Lookup time: " << lookupTime << " ms\n";
        cout << "Average lookup: "
             << lookupTime / LOOKUP_COUNT << " ms\n";
        cout << "Checksum: " << checksum << '\n';

        // Flush remaining database changes.
        indexedTable.flush();
        database.flushAll();
    }
    catch (const exception& error) {
        cerr << "Benchmark failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
