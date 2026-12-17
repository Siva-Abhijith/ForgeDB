
#pragma once

#include <bits/stdc++.h>
#include "disk_manager.h"
#include "catalog.h"
#include "table.h"
#include "page_allocator.h"

using namespace std;

class Database {
private:
    // The disk manager must outlive the allocator.
    DiskManager db;

    // All database components share this allocator.
    PageAllocator pageAllocator;

    Catalog catalog;

    // Creates an initialized empty table page.
    void initializePage(uint32_t pageId) {
        Page emptyPage;

        PageBuffer buffer = serializePage(emptyPage);

        db.writePage(pageId, buffer.data());
    }

public:
    // Opens the database and its catalog.
    explicit Database(
        const string& databaseFile = "database.fdb",
        const string& catalogFile = "catalog.fdb"
    )
        : db(databaseFile),
          pageAllocator(db),
          catalog(catalogFile) {
    }

    // Creates a new table with its own initial page.
    bool createTable(const string& tableName) {

        if (catalog.tableExists(tableName)) {
            return false;
        }

        // Obtain a unique page ID from the shared allocator.
        uint32_t pageId = pageAllocator.allocatePage();

        // Initialize the reserved page.
        initializePage(pageId);

        // Register the new table in the catalog.
        if (!catalog.createTable(tableName, pageId)) {
            return false;
        }

        return true;
    }

    // Opens an existing table.
    unique_ptr<Table> openTable(const string& tableName) {

        if (!catalog.tableExists(tableName)) {
            throw runtime_error(
                "Table does not exist: " + tableName
            );
        }

        // Each table retains its own record ID counter file.
        string counterFile = tableName + "_ids.txt";

        return make_unique<Table>(
            db,
            catalog,
            pageAllocator,
            tableName,
            counterFile
        );
    }

    // Displays all registered tables.
    void listTables() const {
        catalog.listTables();
    }

    // Checks whether a table exists.
    bool tableExists(const string& tableName) const {
        return catalog.tableExists(tableName);
    }

    // Returns the number of registered tables.
    size_t getTableCount() const {
        return catalog.getTableCount();
    }
};
