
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
    const string databaseFile = "table_test.db";
    const string catalogFile = "table_test_catalog.fdb";

    // Remove leftovers from previous successful test runs.
    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove("users_ids.txt");

    try {
        int firstId = -1;
        int lastId = -1;

        // First session: create a table and insert multiple pages.
        {
            Database database(databaseFile, catalogFile);

            check(database.createTable("users"),
                  "Could not create users table");

            // Open the table before using it.
            auto users = database.openTable("users");

            // Insert enough records to create multiple pages.
            for (uint32_t i = 0; i < MAX_RECORDS + 10; i++) {
                int assignedId;
                string name = "User_" + to_string(i);

                check(users->insertRecord(name, assignedId),
                      "Record insertion failed");

                if (i == 0) {
                    firstId = assignedId;
                }

                lastId = assignedId;
            }

            check(users->getPageCount() >= 2,
                  "Multiple pages were not created");

            check(users->getRecordCount() == MAX_RECORDS + 10,
                  "Incorrect record count");

            Record result;

            check(users->findRecord(firstId, result),
                  "Could not find first record");

            check(users->findRecord(lastId, result),
                  "Could not find last record");

            // Test that deleting a record does not move another record.
            uint32_t originalPageId = 0;
            uint32_t originalSlot = 0;

            // Save the location of the second record.
            check(
                users->findRecordLocation(
                    firstId + 1,
                    originalPageId,
                    originalSlot
                ),
                "Could not find record location"
            );

            // Delete the first record.
            check(
                users->deleteRecord(firstId),
                "Could not delete first record"
            );

            // Check the second record's location after deletion.
            uint32_t currentPageId = 0;
            uint32_t currentSlot = 0;

            check(
                users->findRecordLocation(
                    firstId + 1,
                    currentPageId,
                    currentSlot
                ),
                "Could not find record after deletion"
            );

            // Its page and slot must remain unchanged.
            check(
                originalPageId == currentPageId &&
                originalSlot == currentSlot,
                "Record location changed after deletion"
            );

            // The deleted record must no longer be found.
            check(
                !users->findRecord(firstId, result),
                "Deleted first record still exists"
            );

            check(
                users->getRecordCount() == MAX_RECORDS + 9,
                "Incorrect count after stable-slot deletion"
            );

            cout << "[PASS] Stable record locations after deletion\n";
            cout << "[PASS] Multi-page insertion and search\n";
        }

        // Second session: reopen the database and test persistence.
        {
            Database database(databaseFile, catalogFile);

            auto users = database.openTable("users");

            check(users->getRecordCount() == MAX_RECORDS + 9,
                  "Records did not persist after restart");

            Record result;

            // The deleted first record must remain absent.
            check(
                !users->findRecord(firstId, result),
                "Deleted first record returned after restart"
            );

            // The second record must still exist.
            check(
                users->findRecord(firstId + 1, result),
                "Second record did not persist"
            );

            // The last record must still exist.
            check(
                users->findRecord(lastId, result),
                "Last record did not persist"
            );

            // Delete the last record.
            check(users->deleteRecord(lastId),
                  "Could not delete last record");

            check(!users->findRecord(lastId, result),
                  "Deleted last record still exists");

            check(users->getRecordCount() == MAX_RECORDS + 8,
                  "Incorrect record count after second deletion");

            cout << "[PASS] Persistence and deletion\n";
        }

        // Third session: verify deletions survive another restart.
        {
            Database database(databaseFile, catalogFile);

            auto users = database.openTable("users");

            Record result;

            check(!users->findRecord(firstId, result),
                  "Deleted first record returned after restart");

            check(!users->findRecord(lastId, result),
                  "Deleted last record returned after restart");

            check(users->getRecordCount() == MAX_RECORDS + 8,
                  "Incorrect count after restart");

            cout << "[PASS] Deletion persistence\n";
            cout << "[PASS] Stable record locations across restarts\n";
        }

        // Remove isolated test files.
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove("users_ids.txt");

        cout << "\nAll table tests passed.\n";
        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
