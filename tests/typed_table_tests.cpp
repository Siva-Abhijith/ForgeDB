
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <iostream>
#include <string>
#include "storage/database.h"

using namespace std;

int main() {
    const string databaseFile = "typed_table_test.fdb";
    const string catalogFile = "typed_catalog_test.fdb";
    const string counterFile = "typed_cache_ids.txt";

    // Remove leftovers from previous test runs.
    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove(counterFile.c_str());
    remove((catalogFile + ".tmp").c_str());

    uint32_t savedPageId = 0;
    uint32_t savedSlotId = 0;

    // Build the table schema.
    TableSchema schema;

    ColumnDefinition idColumn;
    idColumn.name = "id";
    idColumn.type = ColumnType::INT64;
    idColumn.isPrimaryKey = true;

    ColumnDefinition textColumn;
    textColumn.name = "message";
    textColumn.type = ColumnType::TEXT;
    textColumn.isPrimaryKey = false;

    schema.columns.push_back(idColumn);
    schema.columns.push_back(textColumn);

    // Phase 1: Create a table and insert a typed row.
    {
        Database database(databaseFile, catalogFile);

        assert(database.createTable("cache", schema));

        auto table = database.openTable("cache");

        Row row;
        row.push_back(int64_t(8123456789LL));
        row.push_back(string("ForgeDB survives restart"));

        string error;

        assert(table->insertRow(
            row,
            savedPageId,
            savedSlotId,
            error
        ));

        assert(error.empty());
        assert(table->getRecordCount() == 1);

        // Intentionally do not flush. The committed WAL records must be
        // sufficient to restore the typed page after a restart.
    }

    // Phase 2: Reopen the database and read the saved row.
    {
        Database database(databaseFile, catalogFile);

        assert(database.tableExists("cache"));

        auto table = database.openTable("cache");

        Row restoredRow;
        string error;

        assert(table->readRow(
            savedPageId,
            savedSlotId,
            restoredRow,
            error
        ));

        assert(error.empty());
        assert(restoredRow.size() == 2);

        assert(get<int64_t>(restoredRow[0]) == 8123456789LL);
        assert(get<string>(restoredRow[1]) ==
               "ForgeDB survives restart");

        assert(table->getRecordCount() == 1);

        // Delete the restored row.
        assert(table->deleteRow(
            savedPageId,
            savedSlotId,
            error
        ));

        assert(error.empty());
        assert(table->getRecordCount() == 0);

        // Do not flush the deletion. Recovery must redo its committed WAL
        // image instead of relying on a data-page write before shutdown.
    }

    // Phase 3: Restart again and verify deletion persisted.
    {
        Database database(databaseFile, catalogFile);

        auto table = database.openTable("cache");

        Row restoredRow;
        string error;

        assert(!table->readRow(
            savedPageId,
            savedSlotId,
            restoredRow,
            error
        ));

        assert(table->getRecordCount() == 0);
    }

    // Remove test files.
    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove(counterFile.c_str());

    cout << "All typed table persistence tests passed.\n";

    return 0;
}
