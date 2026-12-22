
#include <bits/stdc++.h>

#include "storage/disk_manager.h"
#include "storage/buffer_pool_manager.h"
#include "storage/page_allocator.h"
#include "storage/slotted_page_manager.h"
#include "storage/table.h"
#include "storage/indexed_table.h"
#include "storage/wal_manager.h"
#include "storage/recovery_manager.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string databaseFile = "indexed_table_test.db";
    const string catalogFile = "indexed_table_catalog_test.db";
    const string counterFile = "indexed_table_counter_test.db";

    uint32_t indexMetadataPageId = NO_INDEX_METADATA_PAGE;

    try {
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove(counterFile.c_str());
        remove((databaseFile + ".wal").c_str());

        // Test 1: Create a typed table and its primary-key index.
        {
            DiskManager disk(databaseFile);
            WalManager wal(databaseFile + ".wal");
            BufferPoolManager pool(8, disk, &wal);
            TransactionManager transactions(wal);
            PageAllocator allocator(disk);
            SlottedPageManager pageManager(pool, &transactions);
            Catalog catalog(catalogFile);

            // Allocate and initialize the first data page.
            uint32_t firstPageId = allocator.allocatePage();

            check(
                pageManager.createPage(firstPageId),
                "Could not create initial typed data page"
            );

            // Define the table schema.
            TableSchema schema;
            schema.columns = {
                {"id", ColumnType::INT64, true},
                {"query", ColumnType::TEXT, false},
                {"answer", ColumnType::TEXT, false}
            };

            string schemaError;

            check(
                schema.isValid(schemaError),
                "Invalid test schema: " + schemaError
            );

            TableInfo info;
            info.name = "cache";
            info.pageIds.push_back(firstPageId);
            info.schema = schema;

            check(
                catalog.createTable(info),
                "Could not create typed table"
            );

            // Open the typed table.
            Table table(
                disk,
                catalog,
                allocator,
                pageManager,
                "cache",
                counterFile
            );

            // Create the indexed table wrapper.
            IndexedTable indexed(
                table,
                catalog,
                allocator,
                pool,
                1,
                &transactions
            );

            indexMetadataPageId =
                indexed.getIndexMetadataPageId();

            string error;

            // Force the index-page write to fail after the row page has
            // already been updated. The shared transaction must undo the row.
            {
                IndexMetadataManager metadataManager(allocator, pool);
                IndexMetadata metadata;
                check(
                    metadataManager.loadMetadata(
                        indexed.getIndexMetadataPageId(), metadata),
                    "Could not load index metadata for rollback test"
                );

                PageBuffer* rootFrame = pool.fetchPage(metadata.rootPageId);
                check(rootFrame != nullptr,
                      "Could not fetch index root for rollback test");
                PageBuffer rootImage = *rootFrame;
                check(pool.unpinPage(metadata.rootPageId),
                      "Could not unpin index root for rollback test");

                auto blocker = transactions.beginTransaction();
                transactions.updatePage(
                    blocker->getTransactionId(),
                    pool,
                    metadata.rootPageId,
                    rootImage
                );

                check(
                    !indexed.insert(
                        100,
                        Row{int64_t(100), string("rollback"), string("must not remain")},
                        error
                    ),
                    "Insert unexpectedly succeeded while the index page was locked"
                );

                Row rolledBackRow;
                check(
                    !indexed.search(100, rolledBackRow, error),
                    "Index entry remained after failed indexed insertion"
                );
                check(
                    table.getRecordCount() == 0,
                    "Table row remained after failed indexed insertion"
                );

                transactions.abortTransaction(blocker->getTransactionId());
            }

            cout << "[PASS] Failed index write rolls back the inserted table row\n";

            // Insert three rows.
            check(
                indexed.insert(
                    101,
                    Row{
                        int64_t(101),
                        string("what is a database"),
                        string("A database stores organized data")
                    },
                    error
                ),
                "First indexed insertion failed: " + error
            );

            check(
                indexed.insert(
                    102,
                    Row{
                        int64_t(102),
                        string("what is an index"),
                        string("An index speeds up data retrieval")
                    },
                    error
                ),
                "Second indexed insertion failed: " + error
            );

            check(
                indexed.insert(
                    103,
                    Row{
                        int64_t(103),
                        string("what is a cache"),
                        string("A cache stores reusable results")
                    },
                    error
                ),
                "Third indexed insertion failed: " + error
            );

            // Each indexed insert must log both the table-page update and
            // the index-page update under one shared transaction ID.
            {
                const auto records = wal.readAll();
                std::unordered_map<uint64_t, size_t> updateCounts;
                for (const WalRecord& record : records) {
                    if (record.type == WalRecordType::UPDATE) {
                        updateCounts[record.transactionId]++;
                    }
                }
                bool foundCombinedTransaction = false;
                for (const auto& entry : updateCounts) {
                    if (entry.second >= 2) {
                        foundCombinedTransaction = true;
                        break;
                    }
                }
                check(
                    foundCombinedTransaction,
                    "Row and index changes were not written in one transaction"
                );
            }

            cout << "[PASS] Typed row insertion through primary-key index\n";
            cout << "[PASS] Row and index page updates share one WAL transaction\n";

            // Force index deletion to fail after the table row is deleted.
            // The transaction must restore the row before returning failure.
            {
                IndexMetadataManager metadataManager(allocator, pool);
                IndexMetadata metadata;
                check(
                    metadataManager.loadMetadata(
                        indexed.getIndexMetadataPageId(), metadata),
                    "Could not load index metadata for delete rollback test"
                );

                PageBuffer* rootFrame = pool.fetchPage(metadata.rootPageId);
                check(rootFrame != nullptr,
                      "Could not fetch index root for delete rollback test");
                PageBuffer rootImage = *rootFrame;
                check(pool.unpinPage(metadata.rootPageId),
                      "Could not unpin index root for delete rollback test");

                auto blocker = transactions.beginTransaction();
                transactions.updatePage(
                    blocker->getTransactionId(),
                    pool,
                    metadata.rootPageId,
                    rootImage
                );

                check(
                    !indexed.erase(103, error),
                    "Delete unexpectedly succeeded while the index page was locked"
                );

                Row restoredRow;
                check(
                    indexed.search(103, restoredRow, error),
                    "Table row was not restored after failed indexed deletion"
                );
                check(
                    get<int64_t>(restoredRow[0]) == 103,
                    "Restored row has the wrong primary key"
                );

                transactions.abortTransaction(blocker->getTransactionId());
            }

            cout << "[PASS] Failed index delete restores the table row\n";

            // Test 2: Reject duplicate primary keys.
            check(
                !indexed.insert(
                    101,
                    Row{
                        int64_t(101),
                        string("duplicate"),
                        string("duplicate")
                    },
                    error
                ),
                "Duplicate primary key was accepted"
            );

            cout << "[PASS] Duplicate primary-key rejection\n";

            // Verify that rejecting the duplicate did not overwrite
            // the original row.
            Row result;

            check(
                indexed.search(101, result, error),
                "Original row 101 disappeared after duplicate insertion"
            );

            check(
                result.size() == 3,
                "Original row 101 has incorrect column count"
            );

            check(
                get<int64_t>(result[0]) == 101,
                "Original row 101 has incorrect primary key"
            );

            check(
                get<string>(result[1]) == "what is a database",
                "Duplicate insertion changed the original query"
            );

            check(
                get<string>(result[2]) ==
                    "A database stores organized data",
                "Duplicate insertion changed the original answer"
            );

            cout << "[PASS] Duplicate insertion preserves original row\n";

            // Test 3: Retrieve a row through the primary-key index.
            check(
                indexed.search(102, result, error),
                "Indexed lookup failed: " + error
            );

            check(
                result.size() == 3,
                "Retrieved row has incorrect column count"
            );

            check(
                get<int64_t>(result[0]) == 102,
                "Retrieved primary key is incorrect"
            );

            check(
                get<string>(result[1]) == "what is an index",
                "Retrieved query text is incorrect"
            );

            check(
                get<string>(result[2]) ==
                    "An index speeds up data retrieval",
                "Retrieved answer text is incorrect"
            );

            cout << "[PASS] Indexed row lookup\n";

            // Test 4: Reject a missing primary key.
            check(
                !indexed.search(999, result, error),
                "Lookup unexpectedly found a missing key"
            );

            cout << "[PASS] Missing primary-key lookup\n";

            // Test 5: Reject deletion of a nonexistent key.
            check(
                !indexed.erase(999, error),
                "Deletion unexpectedly succeeded for a missing key"
            );

            cout << "[PASS] Missing primary-key deletion rejection\n";

            // Verify that the failed deletion did not damage other rows.
            check(
                indexed.search(101, result, error),
                "Row 101 was damaged by missing-key deletion"
            );

            check(
                indexed.search(102, result, error),
                "Row 102 was damaged by missing-key deletion"
            );

            check(
                indexed.search(103, result, error),
                "Row 103 was damaged by missing-key deletion"
            );

            cout << "[PASS] Missing-key deletion preserves existing rows\n";

            // Test 6: Delete one indexed row.
            check(
                indexed.erase(102, error),
                "Indexed deletion failed: " + error
            );

            check(
                !indexed.search(102, result, error),
                "Deleted row is still searchable"
            );

            // Ensure neighboring rows remain accessible.
            check(
                indexed.search(101, result, error),
                "Neighboring row 101 was damaged"
            );

            check(
                indexed.search(103, result, error),
                "Neighboring row 103 was damaged"
            );

            cout << "[PASS] Indexed row deletion\n";

            // Test 7: Deleting the same key twice must fail.
            check(
                !indexed.erase(102, error),
                "Deleting the same key twice unexpectedly succeeded"
            );

            check(
                !indexed.search(102, result, error),
                "Repeated deletion restored or exposed the deleted row"
            );

            cout << "[PASS] Repeated deletion rejection\n";

            // Persist all data and index pages.
            indexed.flush();
            pool.flushAll();
        }

        // Test 8: Reopen the database and recover the index.
        {
            DiskManager disk(databaseFile);
            WalManager wal(databaseFile + ".wal");
            RecoveryManager recovery(wal, disk);
            recovery.recover();
            BufferPoolManager pool(8, disk, &wal);
            TransactionManager transactions(wal);
            PageAllocator allocator(disk);
            SlottedPageManager pageManager(pool, &transactions);
            Catalog catalog(catalogFile);

            Table table(
                disk,
                catalog,
                allocator,
                pageManager,
                "cache",
                counterFile
            );

            // Reopen using the metadata page stored in the catalog.
            IndexedTable indexed(
                table,
                catalog,
                allocator,
                pool,
                1,
                &transactions
            );

            check(
                indexed.getIndexMetadataPageId() ==
                    indexMetadataPageId,
                "Index metadata page changed after reopening"
            );

            Row result;
            string error;

            // Verify that the deleted row stays absent.
            check(
                !indexed.search(102, result, error),
                "Deleted row returned after reopening"
            );

            // Verify that remaining rows survived.
            check(
                indexed.search(101, result, error),
                "Row 101 was lost after reopening"
            );

            check(
                result.size() == 3,
                "Recovered row 101 has incorrect column count"
            );

            check(
                get<int64_t>(result[0]) == 101,
                "Recovered row 101 has incorrect key"
            );

            check(
                get<string>(result[1]) == "what is a database",
                "Recovered row 101 has incorrect query"
            );

            check(
                get<string>(result[2]) ==
                    "A database stores organized data",
                "Recovered row 101 has incorrect answer"
            );

            check(
                indexed.search(103, result, error),
                "Row 103 was lost after reopening"
            );

            check(
                result.size() == 3,
                "Recovered row 103 has incorrect column count"
            );

            check(
                get<int64_t>(result[0]) == 103,
                "Recovered row 103 has incorrect key"
            );

            check(
                get<string>(result[1]) == "what is a cache",
                "Recovered row 103 has incorrect query"
            );

            check(
                get<string>(result[2]) ==
                    "A cache stores reusable results",
                "Recovered row 103 has incorrect answer"
            );

            cout << "[PASS] Indexed table persistence after reopening\n";

            // Verify that a deleted key cannot be deleted again.
            check(
                !indexed.erase(102, error),
                "Deleted key was accepted again after reopening"
            );

            cout << "[PASS] Deleted-key state survives reopening\n";

            // Verify that surviving keys remain searchable.
            check(
                indexed.search(101, result, error),
                "Index entry 101 is invalid after recovery"
            );

            check(
                get<int64_t>(result[0]) == 101,
                "Index entry 101 points to the wrong record"
            );

            check(
                indexed.search(103, result, error),
                "Index entry 103 is invalid after recovery"
            );

            check(
                get<int64_t>(result[0]) == 103,
                "Index entry 103 points to the wrong record"
            );

            cout << "[PASS] Recovered index entries point to valid rows\n";

            indexed.flush();
            pool.flushAll();
        }

        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove(counterFile.c_str());
        remove((databaseFile + ".wal").c_str());

        cout << "\nAll indexed table consistency tests passed.\n";
        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';

        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove(counterFile.c_str());
        remove((databaseFile + ".wal").c_str());

        return 1;
    }
}
