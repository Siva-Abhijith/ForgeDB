#pragma once

#include <bits/stdc++.h>

#include "disk_manager.h"
#include "wal_manager.h"
#include "recovery_manager.h"
#include "buffer_pool_manager.h"
#include "slotted_page_manager.h"
#include "catalog.h"
#include "table.h"
#include "page_allocator.h"

using namespace std;

class Database {
private:
    // Disk manager must be initialized first.
    DiskManager db;

    // WAL must exist before recovery starts.
    WalManager walManager;

    // Shared page cache. Constructed only after recovery completes.
    BufferPoolManager bufferPool;

    // Typed record storage uses the shared buffer pool.
    SlottedPageManager slottedPageManager;

    // Allocates unique disk page IDs.
    PageAllocator pageAllocator;

    // Stores table definitions and page ownership.
    Catalog catalog;

    // Run recovery before constructing the buffer pool.
    static DiskManager& recoverBeforeBufferPool(
        DiskManager& disk,
        WalManager& wal
    ) {
        RecoveryManager recovery(wal, disk);
        recovery.recover();

        return disk;
    }

    // Initializes an empty legacy page.
    void initializePage(uint32_t pageId) {
        Page emptyPage;
        PageBuffer buffer = serializePage(emptyPage);
        db.writePage(pageId, buffer.data());
    }

public:
    explicit Database(
        const string& databaseFile = "database.fdb",
        const string& catalogFile = "catalog.fdb",
        size_t bufferPoolSize = 16
    )
        : db(databaseFile),
          walManager(databaseFile + ".wal"),
          bufferPool(
            bufferPoolSize,
            recoverBeforeBufferPool(db, walManager),
            &walManager
        ),
          slottedPageManager(bufferPool),
          pageAllocator(db),
          catalog(catalogFile) {
    }

    // Creates a legacy table.
    bool createTable(const string& tableName) {
        if (catalog.tableExists(tableName)) {
            return false;
        }

        uint32_t pageId = pageAllocator.allocatePage();
        initializePage(pageId);

        return catalog.createTable(tableName, pageId);
    }

    // Opens a table with the shared typed storage manager.
    unique_ptr<Table> openTable(const string& tableName) {
        if (!catalog.tableExists(tableName)) {
            throw runtime_error(
                "Table does not exist: " + tableName
            );
        }

        string counterFile = tableName + "_ids.txt";

        return make_unique<Table>(
            db,
            catalog,
            pageAllocator,
            slottedPageManager,
            tableName,
            counterFile
        );
    }

    // Creates a table with a typed schema.
    bool createTable(
        const string& tableName,
        const TableSchema& schema
    ) {
        if (catalog.tableExists(tableName)) {
            return false;
        }

        string error;

        if (!schema.isValid(error)) {
            throw runtime_error("Invalid table schema: " + error);
        }

        // Allocate and initialize the first slotted data page.
        uint32_t pageId = pageAllocator.allocatePage();

        if (!slottedPageManager.createPage(pageId)) {
            throw runtime_error(
                "Could not initialize typed table page"
            );
        }

        // Store the schema and page ownership in the catalog.
        TableInfo info;
        info.name = tableName;
        info.pageIds.push_back(pageId);
        info.schema = schema;

        return catalog.createTable(info);
    }

    // Provides access to the disk manager.
    DiskManager& getDiskManager() {
        return db;
    }

    // Provides access to the WAL manager.
    WalManager& getWalManager() {
        return walManager;
    }

    // Provides access to the shared buffer pool.
    BufferPoolManager& getBufferPoolManager() {
        return bufferPool;
    }

    // Provides access to typed page storage.
    SlottedPageManager& getSlottedPageManager() {
        return slottedPageManager;
    }

    // Provides access to the page allocator.
    PageAllocator& getPageAllocator() {
        return pageAllocator;
    }

    // Provides access to the catalog.
    Catalog& getCatalog() {
        return catalog;
    }

    // Flushes dirty cached pages.
    void flushAll() {
        bufferPool.flushAll();
    }

    // Lists all registered tables.
    void listTables() const {
        catalog.listTables();
    }

    bool tableExists(const string& tableName) const {
        return catalog.tableExists(tableName);
    }

    size_t getTableCount() const {
        return catalog.getTableCount();
    }
};