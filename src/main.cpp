
#include <bits/stdc++.h>
#include "storage/database.h"

using namespace std;

int main() {
    try {
        // Open the database and its table catalog.
        Database database("database_test.db", "catalog_test.fdb");

        cout << "============================\n";
        cout << "       ForgeDB Database\n";
        cout << "============================\n";

        while (true) {
            cout << "\n1. Create table\n";
            cout << "2. List tables\n";
            cout << "3. Insert record\n";
            cout << "4. Show all records\n";
            cout << "5. Find record by ID\n";
            cout << "6. Delete record by ID\n";
            cout << "7. Exit\n";
            cout << "Choose: ";

            int choice;

            if (!(cin >> choice)) {
                break;
            }

            if (choice == 1) {
                string tableName;

                cout << "Enter table name: ";
                cin >> tableName;

                if (database.createTable(tableName)) {
                    cout << "Table created successfully.\n";
                } else {
                    cout << "Table already exists.\n";
                }
            }
            else if (choice == 2) {
                database.listTables();
            }
            else if (choice == 3) {
                string tableName;
                string name;
                int assignedId;

                cout << "Enter table name: ";
                cin >> tableName;

                cout << "Enter record name: ";
                getline(cin >> ws, name);

                auto table = database.openTable(tableName);

                if (table->insertRecord(name, assignedId)) {
                    cout << "Record inserted with ID: "
                         << assignedId << '\n';
                } else {
                    cout << "Record insertion failed.\n";
                }
            }
            else if (choice == 4) {
                string tableName;

                cout << "Enter table name: ";
                cin >> tableName;

                auto table = database.openTable(tableName);
                table->printAll();
            }
            else if (choice == 5) {
                string tableName;
                int id;

                cout << "Enter table name: ";
                cin >> tableName;

                cout << "Enter record ID: ";

                if (!(cin >> id)) {
                    cin.clear();
                    cin.ignore(
                        numeric_limits<streamsize>::max(), '\n'
                    );

                    cout << "Invalid ID.\n";
                    continue;
                }

                auto table = database.openTable(tableName);

                Record result;

                if (table->findRecord(id, result)) {
                    cout << "Found: " << result.id
                         << " - " << result.name << '\n';
                } else {
                    cout << "Record not found.\n";
                }
            }
            else if (choice == 6) {
                string tableName;
                int id;

                cout << "Enter table name: ";
                cin >> tableName;

                cout << "Enter ID to delete: ";

                if (!(cin >> id)) {
                    cin.clear();
                    cin.ignore(
                        numeric_limits<streamsize>::max(), '\n'
                    );

                    cout << "Invalid ID.\n";
                    continue;
                }

                auto table = database.openTable(tableName);

                if (table->deleteRecord(id)) {
                    cout << "Record deleted.\n";
                } else {
                    cout << "Record not found.\n";
                }
            }
            else if (choice == 7) {
                cout << "Closing ForgeDB.\n";
                break;
            }
            else {
                cout << "Invalid choice.\n";
            }
        }
    }
    catch (const exception& error) {
        cerr << "ForgeDB Error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
