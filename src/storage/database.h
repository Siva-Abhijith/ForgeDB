
#pragma once

#include <bits/stdc++.h>
#include "disk_manager.h"
#include "catalog.h"
#include "table.h"

using namespace std;

class Database {
private:
    DiskManager db;
    Catalog catalog;

    // Creates an empty page on disk.
    void initializePage(uint32_t pageId) {
        Page emptyPage;

        PageBuffer buffer = serializePage(emptyPage);

        db.writePage(pageId, buffer.data());
    }

public:
    // Opens a database and its catalog.
    explicit Database(
        const string& databaseFile = "database.fdb",
        const string& catalogFile = "catalog.fdb"
    ) : db(databaseFile), catalog(catalogFile) {}

    // Creates a new table with its own initial page.
    bool createTable(const string& tableName) {
        if (catalog.tableExists(tableName)) {
            return false;
        }

        // Allocate a page that no existing table owns.
        uint32_t pageId = catalog.allocatePageId(db.getPageCount());

        // Write the empty page before registering it.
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
            throw runtime_error("Table does not exist: " + tableName);
        }

        // Each table receives its own ID counter file.
        string counterFile = tableName + "_ids.txt";

        return make_unique<Table>(
            db,
            catalog,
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
