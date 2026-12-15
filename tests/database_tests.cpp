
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
