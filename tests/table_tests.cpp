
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

            auto users = database.openTable("users");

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

            cout << "[PASS] Multi-page insertion and search\n";
        }

        // Second session: reopen the database and test persistence.
        {
            Database database(databaseFile, catalogFile);

            auto users = database.openTable("users");

            check(users->getRecordCount() == MAX_RECORDS + 10,
                  "Records did not persist after restart");

            Record result;

            check(users->findRecord(firstId, result),
                  "First record did not persist");

            check(users->findRecord(lastId, result),
                  "Last record did not persist");

            check(users->deleteRecord(lastId),
                  "Could not delete last record");

            check(!users->findRecord(lastId, result),
                  "Deleted record still exists");

            check(users->getRecordCount() == MAX_RECORDS + 9,
                  "Incorrect record count after deletion");

            cout << "[PASS] Persistence and deletion\n";
        }

        // Third session: verify that deletion survives another restart.
        {
            Database database(databaseFile, catalogFile);

            auto users = database.openTable("users");

            Record result;

            check(!users->findRecord(lastId, result),
                  "Deleted record returned after restart");

            check(users->getRecordCount() == MAX_RECORDS + 9,
                  "Incorrect count after restart");

            cout << "[PASS] Deletion persistence\n";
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
