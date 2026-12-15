
#include <bits/stdc++.h>
#include "execution/executor.h"

using namespace std;

// Checks a test condition.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

// Converts SQL text into a parsed Statement.
Statement parseSQL(const string& sql) {
    Lexer lexer(sql);
    Parser parser(lexer.tokenize());
    return parser.parse();
}

int main() {
    const string databaseFile = "executor_test.db";
    const string catalogFile = "executor_test_catalog.fdb";

    remove(databaseFile.c_str());
    remove(catalogFile.c_str());
    remove("users_ids.txt");

    try {
        Database database(databaseFile, catalogFile);
        Executor executor(database);

        // Create a table through SQL.
        executor.execute(parseSQL("CREATE TABLE users;"));

        // Insert a record through SQL.
        executor.execute(
            parseSQL("INSERT INTO users VALUES ('Siva');")
        );

        // Verify the inserted record using a fresh table object.
        {
            auto users = database.openTable("users");
            Record result;

            check(users->findRecord(1, result),
                  "Inserted record was not found");

            check(string(result.name) == "Siva",
                  "Inserted record has incorrect name");
        }

        // Select the inserted record through SQL.
        executor.execute(
            parseSQL("SELECT * FROM users WHERE id = 1;")
        );

        // Delete the record through SQL.
        executor.execute(
            parseSQL("DELETE FROM users WHERE id = 1;")
        );

        // Reopen the table so the check reads the latest disk state.
        {
            auto users = database.openTable("users");
            Record result;

            check(!users->findRecord(1, result),
                  "Record was not deleted");

            check(users->getRecordCount() == 0,
                  "Record count was not updated");

            cout << "[PASS] Record deletion verified\n";
        }

        cout << "\nAll executor tests passed.\n";

        remove(databaseFile.c_str());
        remove(catalogFile.c_str());
        remove("users_ids.txt");

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
