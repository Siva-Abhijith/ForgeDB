
#include <bits/stdc++.h>
#include "storage/database.h"

using namespace std;

// Stops the test immediately when a condition fails.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string databaseFile = "multi_table_test.db";
    const string catalogFile = "multi_table_catalog.fdb";

    // Clean up files left by an earlier test run.
    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove("users_ids.txt");
    remove("products_ids.txt");

    try {
        int userId = -1;
        int productId = -1;

        // Create two tables and fill both beyond one page.
        {
            Database database(databaseFile, catalogFile);

            check(database.createTable("users"),
                  "Could not create users table");

            check(database.createTable("products"),
                  "Could not create products table");

            auto users = database.openTable("users");
            auto products = database.openTable("products");

            for (uint32_t i = 0; i < MAX_RECORDS + 5; i++) {
                int assignedId;
                string name = "User_" + to_string(i);

                check(users->insertRecord(name, assignedId),
                      "Could not insert user");

                if (i == 0) {
                    userId = assignedId;
                }
            }

            for (uint32_t i = 0; i < MAX_RECORDS + 5; i++) {
                int assignedId;
                string name = "Product_" + to_string(i);

                check(products->insertRecord(name, assignedId),
                      "Could not insert product");

                if (i == 0) {
                    productId = assignedId;
                }
            }

            // Both tables should have needed multiple pages.
            check(users->getPageCount() >= 2,
                  "Users table did not grow to multiple pages");

            check(products->getPageCount() >= 2,
                  "Products table did not grow to multiple pages");

            check(users->getRecordCount() == MAX_RECORDS + 5,
                  "Incorrect users record count");

            check(products->getRecordCount() == MAX_RECORDS + 5,
                  "Incorrect products record count");

            cout << "[PASS] Multiple tables and multi-page insertion\n";
        }

        // Reopen the database and verify table isolation.
        {
            Database database(databaseFile, catalogFile);

            check(database.tableExists("users"),
                  "Users table missing after restart");

            check(database.tableExists("products"),
                  "Products table missing after restart");

            auto users = database.openTable("users");
            auto products = database.openTable("products");

            Record result;

            check(users->findRecord(userId, result),
                  "Could not find user after restart");

            check(string(result.name) == "User_0",
                  "Users table returned incorrect data");

            check(products->findRecord(productId, result),
                  "Could not find product after restart");

            check(string(result.name) == "Product_0",
                  "Products table returned incorrect data");

            check(users->getRecordCount() == MAX_RECORDS + 5,
                  "Users records did not persist");

            check(products->getRecordCount() == MAX_RECORDS + 5,
                  "Products records did not persist");

            cout << "[PASS] Table isolation and persistence\n";
        }

        // Clean up test data.
        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove("users_ids.txt");
        remove("products_ids.txt");

        cout << "\nAll multi-table tests passed.\n";
        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
