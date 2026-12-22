
#include <bits/stdc++.h>
#include "storage/database.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string databaseFile = "database_test.db";
    const string catalogFile = "database_test_catalog.txt";

    // Clean up previous successful test files.
    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove("users_ids.txt");
    remove("products_ids.txt");

    try {
        int userId = -1;
        int productId = -1;

        {
            Database database(databaseFile, catalogFile);

            check(database.createTable("users"),
                  "Could not create users table");

            check(database.createTable("products"),
                  "Could not create products table");

            check(!database.createTable("users"),
                  "Duplicate table creation was allowed");

            // Insert into users.
            auto users = database.openTable("users");

            check(users->insertRecord("Siva", userId),
                  "Could not insert user");

            // Insert into products.
            auto products = database.openTable("products");

            check(products->insertRecord("Laptop", productId),
                  "Could not insert product");

            check(users->getRecordCount() == 1,
                  "Incorrect users record count");

            check(products->getRecordCount() == 1,
                  "Incorrect products record count");

            cout << "[PASS] Independent table creation and insertion\n";
        }

        // Reopen the database and verify persistence.
        {
            Database database(databaseFile, catalogFile);

            check(database.getTableCount() == 2,
                  "Table catalog did not persist");

            auto users = database.openTable("users");
            auto products = database.openTable("products");

            Record result;

            check(users->findRecord(userId, result),
                  "User did not persist");

            check(string(result.name) == "Siva",
                  "Incorrect user record");

            check(products->findRecord(productId, result),
                  "Product did not persist");

            check(string(result.name) == "Laptop",
                  "Incorrect product record");

            cout << "[PASS] Multiple tables persisted after restart\n";
        }

        // A failed catalog publication may leave an unowned reserved page,
        // but the allocator must never reuse that page ID after restart.
        const string failedDatabaseFile = "database_catalog_failure.db";
        const string validCatalogFile = "database_catalog_recovery.fdb";
        const string missingCatalogFile = "missing_catalog_directory/catalog.fdb";
        remove(failedDatabaseFile.c_str());
        remove(validCatalogFile.c_str());
        remove((failedDatabaseFile + ".wal").c_str());

        {
            Database database(failedDatabaseFile, missingCatalogFile);
            bool creationFailed = false;

            try {
                database.createTable("orphaned");
            } catch (const exception&) {
                creationFailed = true;
            }

            check(creationFailed, "Table creation unexpectedly succeeded with an invalid catalog path");
            check(
                database.getDiskManager().getPageCount() == 1,
                "Failed table creation did not preserve its page reservation"
            );
        }

        {
            Database database(failedDatabaseFile, validCatalogFile);
            check(database.createTable("survivor"), "Could not create table after failed catalog publication");

            TableInfo survivor;
            check(database.getCatalog().getTable("survivor", survivor), "Surviving table was not cataloged");
            check(
                survivor.pageIds.size() == 1 && survivor.pageIds[0] == 1,
                "Allocator reused an orphaned page ID after restart"
            );
        }

        remove(failedDatabaseFile.c_str());
        remove((failedDatabaseFile + ".wal").c_str());
        remove(validCatalogFile.c_str());

        // A committed page update must be redone even when its dirty buffer
        // was never flushed before the Database instance is destroyed.
        const string committedDatabaseFile = "database_committed_recovery.db";
        const string committedCatalogFile = "database_committed_recovery.fdb";
        remove(committedDatabaseFile.c_str());
        remove((committedDatabaseFile + ".wal").c_str());
        remove(committedCatalogFile.c_str());

        uint32_t committedPageId = 0;
        PageBuffer committedImage{};
        committedImage.fill(static_cast<char>(0x5A));

        {
            Database database(committedDatabaseFile, committedCatalogFile);
            committedPageId = database.getPageAllocator().allocatePage();

            auto transaction = database.getTransactionManager().beginTransaction();
            database.getTransactionManager().updatePage(
                transaction->getTransactionId(),
                database.getBufferPoolManager(),
                committedPageId,
                committedImage
            );
            database.getTransactionManager().commitTransaction(
                transaction->getTransactionId()
            );
            // Intentionally do not flush the buffer pool. COMMIT is durable.
        }

        {
            Database database(committedDatabaseFile, committedCatalogFile);
            PageBuffer recoveredImage{};
            database.getDiskManager().readPage(
                committedPageId,
                recoveredImage.data()
            );
            check(
                recoveredImage == committedImage,
                "Committed page update was not redone during database startup"
            );
        }

        remove(committedDatabaseFile.c_str());
        remove((committedDatabaseFile + ".wal").c_str());
        remove(committedCatalogFile.c_str());

        // An incomplete transaction may have written its dirty page to disk.
        // Startup recovery must restore the before-image before opening tables.
        const string incompleteDatabaseFile = "database_incomplete_recovery.db";
        const string incompleteCatalogFile = "database_incomplete_recovery.fdb";
        remove(incompleteDatabaseFile.c_str());
        remove((incompleteDatabaseFile + ".wal").c_str());
        remove(incompleteCatalogFile.c_str());

        uint32_t incompletePageId = 0;
        PageBuffer incompleteImage{};
        incompleteImage.fill(static_cast<char>(0x6B));

        {
            Database database(incompleteDatabaseFile, incompleteCatalogFile);
            incompletePageId = database.getPageAllocator().allocatePage();

            auto transaction = database.getTransactionManager().beginTransaction();
            database.getTransactionManager().updatePage(
                transaction->getTransactionId(),
                database.getBufferPoolManager(),
                incompletePageId,
                incompleteImage
            );

            // Force the uncommitted image to disk. BufferPoolManager flushes
            // the WAL first, so recovery has the UPDATE record after restart.
            database.flushAll();
            // Intentionally omit COMMIT and ABORT to simulate a crash.
        }

        {
            Database database(incompleteDatabaseFile, incompleteCatalogFile);
            PageBuffer recoveredImage{};
            database.getDiskManager().readPage(
                incompletePageId,
                recoveredImage.data()
            );
            check(
                all_of(
                    recoveredImage.begin(),
                    recoveredImage.end(),
                    [](char value) { return value == 0; }
                ),
                "Incomplete transaction was not undone during database startup"
            );
        }

        remove(incompleteDatabaseFile.c_str());
        remove((incompleteDatabaseFile + ".wal").c_str());
        remove(incompleteCatalogFile.c_str());

        // Remove isolated test files.
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove("users_ids.txt");
        remove("products_ids.txt");

        cout << "\nAll database tests passed.\n";
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }

    return 0;
}
