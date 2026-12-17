
#include <bits/stdc++.h>
#include "storage/catalog.h"

using namespace std;

// Throws an error when a test condition fails.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string testFile = "schema_catalog_test.fdb";
    const string legacyFile = "legacy_catalog_test.fdb";

    try {
        remove(testFile.c_str());
        remove(legacyFile.c_str());

        // Test 1: Create a table with a schema.
        uint32_t metadataPageId = 8;

        TableSchema schema;

        schema.columns.push_back({
            "k",
            ColumnType::INT64,
            true
        });

        schema.columns.push_back({
            "query",
            ColumnType::TEXT,
            false
        });

        schema.columns.push_back({
            "answer",
            ColumnType::TEXT,
            false
        });

        schema.columns.push_back({
            "expires_at",
            ColumnType::INT64,
            false
        });

        string validationError;

        check(
            schema.isValid(validationError),
            "Valid schema was rejected: " + validationError
        );

        {
            Catalog catalog(testFile);

            TableInfo info;
            info.name = "cache";
            info.pageIds = { 3, 4 };
            info.schema = schema;
            info.indexMetadataPageId = metadataPageId;

            check(
                catalog.createTable(info),
                "Could not create schema table"
            );

            check(
                catalog.tableExists("cache"),
                "Created table was not registered"
            );

            cout << "[PASS] Schema table creation\n";
        }

        // Test 2: Reopen and recover the schema.
        {
            Catalog catalog(testFile);

            TableInfo recovered;

            check(
                catalog.getTable("cache", recovered),
                "Could not recover table metadata"
            );

            check(
                recovered.name == "cache",
                "Recovered table name is incorrect"
            );

            check(
                recovered.pageIds.size() == 2,
                "Recovered data page count is incorrect"
            );

            check(
                recovered.pageIds[0] == 3 &&
                recovered.pageIds[1] == 4,
                "Recovered page IDs are incorrect"
            );

            check(
                recovered.schema.columns.size() == 4,
                "Recovered column count is incorrect"
            );

            check(
                recovered.schema.columns[0].name == "k" &&
                recovered.schema.columns[0].type == ColumnType::INT64 &&
                recovered.schema.columns[0].isPrimaryKey,
                "Primary-key definition was not recovered"
            );

            check(
                recovered.schema.columns[1].name == "query" &&
                recovered.schema.columns[1].type == ColumnType::TEXT,
                "TEXT column was not recovered"
            );

            check(
                recovered.indexMetadataPageId == metadataPageId,
                "Index metadata page ID was not recovered"
            );

            cout << "[PASS] Schema persistence and recovery\n";
        }

        // Test 3: Add a page and verify it survives reopening.
        {
            Catalog catalog(testFile);

            check(
                catalog.addPage("cache", 9),
                "Could not add a table page"
            );
        }

        {
            Catalog catalog(testFile);

            TableInfo recovered;

            check(
                catalog.getTable("cache", recovered),
                "Could not reopen table after adding a page"
            );

            check(
                recovered.pageIds.size() == 3 &&
                recovered.pageIds[2] == 9,
                "Added page was not persisted"
            );

            cout << "[PASS] Schema survives catalog updates\n";
        }

        // Test 4: Reject duplicate column names.
        {
            TableSchema invalidSchema;

            invalidSchema.columns.push_back({
                "name",
                ColumnType::TEXT,
                false
            });

            invalidSchema.columns.push_back({
                "NAME",
                ColumnType::INT64,
                false
            });

            check(
                !invalidSchema.isValid(validationError),
                "Duplicate column names were accepted"
            );
        }

        // Test 5: Reject a TEXT primary key.
        {
            TableSchema invalidSchema;

            invalidSchema.columns.push_back({
                "key",
                ColumnType::TEXT,
                true
            });

            check(
                !invalidSchema.isValid(validationError),
                "TEXT primary key was accepted"
            );
        }

        // Test 6: Reject multiple primary keys.
        {
            TableSchema invalidSchema;

            invalidSchema.columns.push_back({
                "first_key",
                ColumnType::INT64,
                true
            });

            invalidSchema.columns.push_back({
                "second_key",
                ColumnType::INT64,
                true
            });

            check(
                !invalidSchema.isValid(validationError),
                "Multiple primary keys were accepted"
            );
        }

        cout << "[PASS] Invalid schema rejection\n";

        // Test 7: Load an original-format catalog.
        {
            ofstream legacy(legacyFile);

            legacy << "1\n";
            legacy << "users 2 10 11\n";
        }

        {
            Catalog catalog(legacyFile);

            TableInfo recovered;

            check(
                catalog.getTable("users", recovered),
                "Could not load legacy table"
            );

            check(
                recovered.pageIds.size() == 2,
                "Legacy page count is incorrect"
            );

            check(
                recovered.schema.columns.empty(),
                "Legacy table should not have a schema"
            );

            check(
                recovered.indexMetadataPageId == NO_INDEX_METADATA_PAGE,
                "Legacy index metadata should be unassigned"
            );

            cout << "[PASS] Legacy catalog compatibility\n";
        }

        remove(testFile.c_str());
        remove(legacyFile.c_str());

        cout << "\nAll schema catalog tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';

        remove(testFile.c_str());
        remove(legacyFile.c_str());

        return 1;
    }
}
