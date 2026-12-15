
#include <bits/stdc++.h>
#include "storage/table.h"

using namespace std;

// Checks a condition and stops the test if it fails.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {

    const string databaseFile = "table_test.db";
    const string counterFile = "table_test_ids.txt";

    // Remove leftovers from previous successful test runs.
    remove(databaseFile.c_str());
    remove(counterFile.c_str());

    try {

        DiskManager db(databaseFile);

        int firstId = -1;
        int lastId = -1;

        // First session: insert and inspect records.
        {
            Table users(db, 1, counterFile);

            // Insert enough records to require multiple pages.
            for (uint32_t i = 0; i < MAX_RECORDS + 10; i++) {

                int assignedId;

                string name = "User_" + to_string(i);

                check(
                    users.insertRecord(name, assignedId),
                    "Record insertion failed"
                );

                if (i == 0) {
                    firstId = assignedId;
                }

                lastId = assignedId;
            }

            check(
                users.getPageCount() >= 2,
                "Multiple pages were not created"
            );

            check(
                users.getRecordCount() == MAX_RECORDS + 10,
                "Incorrect record count"
            );

            Record result;

            check(
                users.findRecord(firstId, result),
                "Could not find first record"
            );

            check(
                users.findRecord(lastId, result),
                "Could not find last record"
            );

            cout << "[PASS] Multi-page insertion and search\n";
        }

        // Second session: reopen the database and verify persistence.
        {
            Table users(db, 1, counterFile);

            check(
                users.getRecordCount() == MAX_RECORDS + 10,
                "Records did not persist after restart"
            );

            Record result;

            check(
                users.findRecord(firstId, result),
                "First record did not persist"
            );

            check(
                users.findRecord(lastId, result),
                "Last record did not persist"
            );

            // Delete a record from the last page.
            check(
                users.deleteRecord(lastId),
                "Could not delete last record"
            );

            check(
                !users.findRecord(lastId, result),
                "Deleted record still exists"
            );

            check(
                users.getRecordCount() == MAX_RECORDS + 9,
                "Incorrect count after deletion"
            );

            cout << "[PASS] Persistence and deletion\n";
        }

        // Third session: verify that deletion also persists.
        {
            Table users(db, 1, counterFile);

            Record result;

            check(
                !users.findRecord(lastId, result),
                "Deleted record returned after restart"
            );

            check(
                users.getRecordCount() == MAX_RECORDS + 9,
                "Incorrect record count after restart"
            );

            cout << "[PASS] Deletion persistence\n";
        }

        // Clean up the isolated test database.
        remove(databaseFile.c_str());
        remove(counterFile.c_str());

        cout << "\nAll table tests passed.\n";

        return 0;
    }
    catch (const exception& error) {

        cerr << "\n[FAIL] " << error.what() << '\n';

        // Keep test files after failure so the problem can be investigated.
        return 1;
    }
}
