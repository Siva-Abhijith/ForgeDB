
#include <bits/stdc++.h>
#include "storage/table.h"

using namespace std;

int main()
{
    try
    {
        DiskManager db("database.fdb");
        Table users(db);

        cout << "ForgeDB - Users Table\n";
        while (true)
        {
            cout << "\n1. Insert record\n";
            cout << "2. Show all records\n";
            cout << "3. Find record by ID\n";
            cout << "4. Delete record by ID\n";
            cout << "5. Exit\n";
            cout << "Choose: ";

            int choice;
            if (!(cin >> choice))
            {
                break;
            }

            if (choice == 1)
            {
                string name;
                int assignedId;

                cout << "Enter name: ";
                getline(cin >> ws, name);

                if (users.insertRecord(name, assignedId))
                {
                    cout << "Record inserted with ID: "
                         << assignedId << '\n';
                }
                else
                {
                    cout << "Could not insert record. "
                         << "The table may be full or out of IDs.\n";
                }
            }
            else if (choice == 2)
            {
                users.printAll();
            }
            else if (choice == 3)
            {
                int id;
                Record result;

                cout << "Enter ID: ";

                if (!(cin >> id))
                {
                    cin.clear();
                    cin.ignore(numeric_limits<streamsize>::max(), '\n');
                    cout << "Invalid ID.\n";
                    continue;
                }

                if (users.findRecord(id, result))
                {
                    cout << "Found: " << result.id
                         << " - " << result.name << '\n';
                }
                else
                {
                    cout << "Record not found.\n";
                }
            }
            else if (choice == 4) {
                int id;
            
                cout << "Enter ID to delete: ";
            
                if (!(cin >> id)) {
                    cin.clear();
                    cin.ignore(numeric_limits<streamsize>::max(), '\n');
                    cout << "Invalid ID.\n";
                    continue;
                }
            
                if (users.deleteRecord(id)) {
                    cout << "Record deleted.\n";
                } else {
                    cout << "Record not found.\n";
                }
            }
            else if (choice == 5) {
                cout << "Closing ForgeDB.\n";
                break;
            }
            else
            {
                cout << "Invalid choice.\n";
            }
        }
    }
    catch (const exception &error)
    {
        cerr << "Error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
