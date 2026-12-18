
#include <bits/stdc++.h>
#include <chrono>

#include "storage/disk_manager.h"
#include "storage/buffer_pool_manager.h"
#include "storage/page_allocator.h"
#include "storage/slotted_page_manager.h"
#include "storage/table.h"
#include "storage/indexed_table.h"

using namespace std;
using namespace chrono;

// Benchmark configuration.
constexpr int RECORD_COUNT = 10000;
constexpr int LOOKUP_COUNT = 1000;

void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string databaseFile = "benchmark_test.db";
    const string catalogFile = "benchmark_catalog_test.db";
    const string counterFile = "benchmark_counter_test.db";

    try {
        // Remove files left by an earlier benchmark run.
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove(counterFile.c_str());

        DiskManager disk(databaseFile);
        BufferPoolManager pool(32, disk);
        PageAllocator allocator(disk);
        SlottedPageManager pageManager(pool);
        Catalog catalog(catalogFile);

        // Create the first data page.
        uint32_t firstPageId = allocator.allocatePage();

        check(
            pageManager.createPage(firstPageId),
            "Could not create initial data page"
        );

        // Define the benchmark table.
        TableSchema schema;
        schema.columns = {
            {"id", ColumnType::INT64, true},
            {"query", ColumnType::TEXT, false},
            {"answer", ColumnType::TEXT, false}
        };

        string error;

        check(schema.isValid(error), "Invalid schema: " + error);

        TableInfo info;
        info.name = "benchmark";
        info.pageIds.push_back(firstPageId);
        info.schema = schema;

        check(catalog.createTable(info), "Could not create benchmark table");

        // Open the table and its primary-key index.
        Table table(
            disk, catalog, allocator,
            pageManager, "benchmark", counterFile
        );

        IndexedTable indexed(
            table, catalog, allocator, pool, 1
        );

        cout << "Inserting " << RECORD_COUNT << " records...\n";

        // Insert deterministic records for repeatable tests.
        for (int64_t id = 1; id <= RECORD_COUNT; id++) {
            Row row = {
                id,
                string("query number ") + to_string(id),
                string("answer number ") + to_string(id)
            };

            check(
                indexed.insert(id, row, error),
                "Insertion failed: " + error
            );
        }

        check(
            table.getRecordCount() == RECORD_COUNT,
            "Incorrect record count after insertion"
        );

        indexed.flush();
        pool.flushAll();

        cout << "Inserted " << RECORD_COUNT << " records.\n";

        // Use the same keys for both lookup methods.
        vector<int64_t> lookupKeys;

        for (int i = 0; i < LOOKUP_COUNT; i++) {
            // Spread lookups throughout the table.
            int64_t key =
                1 + (static_cast<int64_t>(i) * RECORD_COUNT)
                    / LOOKUP_COUNT;

            lookupKeys.push_back(key);
        }

        // Benchmark indexed lookups.
        volatile int64_t indexedChecksum = 0;

        auto indexedStart = steady_clock::now();

        for (int64_t key : lookupKeys) {
            Row result;

            check(
                indexed.search(key, result, error),
                "Indexed lookup failed: " + error
            );

            check(
                get<int64_t>(result[0]) == key,
                "Indexed lookup returned the wrong record"
            );

            indexedChecksum += get<int64_t>(result[0]);
        }

        auto indexedEnd = steady_clock::now();

        // Benchmark full-table scans.
        volatile int64_t scanChecksum = 0;

        auto scanStart = steady_clock::now();

        for (int64_t key : lookupKeys) {
            vector<Row> rows;

            check(
                table.scanRows(rows, error),
                "Full-table scan failed: " + error
            );

            bool found = false;

            for (const Row& row : rows) {
                if (get<int64_t>(row[0]) == key) {
                    scanChecksum += get<int64_t>(row[0]);
                    found = true;
                    break;
                }
            }

            check(found, "Full scan could not find key " + to_string(key));
        }

        auto scanEnd = steady_clock::now();

        // Confirm that both methods processed identical keys.
        check(
            indexedChecksum == scanChecksum,
            "Indexed and scan results do not match"
        );

        auto indexedTime =
            duration_cast<milliseconds>(
                indexedEnd - indexedStart
            ).count();

        auto scanTime =
            duration_cast<milliseconds>(
                scanEnd - scanStart
            ).count();

        cout << "\n========== ForgeDB Benchmark ==========\n";
        cout << "Records: " << RECORD_COUNT << '\n';
        cout << "Lookups: " << LOOKUP_COUNT << '\n';
        cout << "Indexed lookup: " << indexedTime << " ms\n";
        cout << "Full scan:      " << scanTime << " ms\n";

        if (indexedTime > 0) {
            cout << "Scan / index ratio: "
                 << fixed << setprecision(2)
                 << static_cast<double>(scanTime) / indexedTime
                 << "x\n";
        }

        cout << "Result verification: PASSED\n";
        cout << "=======================================\n";

        indexed.flush();
        pool.flushAll();

        // Remove benchmark files after successful completion.
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove(counterFile.c_str());

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
