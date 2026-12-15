
#pragma once

#include <bits/stdc++.h>
#include "storage/database.h"
#include "sql/parser.h"

using namespace std;

// Executes parsed SQL statements using the Database storage layer.
class Executor {
private:
    Database& database;

    // Executes CREATE TABLE.
    void executeCreate(const Statement& statement) {
        bool created = database.createTable(statement.tableName);

        if (!created) {
            cout << "Table already exists: "
                 << statement.tableName << '\n';
            return;
        }

        cout << "Table created: "
             << statement.tableName << '\n';
    }

    // Executes INSERT INTO.
    void executeInsert(const Statement& statement) {
        // Open the requested table.
        auto table = database.openTable(statement.tableName);

        // Generate the record name from the parsed value.
        string name = statement.stringValue;

        // Insert the record and let the table generate its ID.
        int assignedId = -1;

        if (!table->insertRecord(name, assignedId)) {
            throw runtime_error("Could not insert record");
        }

        cout << "Record inserted successfully.\n";
        cout << "Generated ID: " << assignedId << '\n';
    }

    // Executes SELECT * FROM.
    void executeSelect(const Statement& statement) {
        auto table = database.openTable(statement.tableName);

        // A WHERE condition searches for one record by ID.
        if (statement.hasWhere) {
            if (statement.columnName != "id") {
                throw runtime_error("Only WHERE id is supported");
            }

            Record result;

            if (table->findRecord(statement.numberValue, result)) {
                cout << "ID: " << result.id
                     << " | Name: " << result.name << '\n';
            }
            else {
                cout << "No matching record found.\n";
            }

            return;
        }

        // Without WHERE, display every record.
        table->printAll();
    }

    // Executes DELETE FROM.
    void executeDelete(const Statement& statement) {
        if (!statement.hasWhere) {
            throw runtime_error(
                "DELETE requires a WHERE id condition"
            );
        }

        if (statement.columnName != "id") {
            throw runtime_error("Only WHERE id is supported");
        }

        auto table = database.openTable(statement.tableName);

        if (table->deleteRecord(statement.numberValue)) {
            cout << "Record deleted successfully.\n";
        }
        else {
            cout << "No matching record found.\n";
        }
    }

public:
    // The executor uses an existing Database instance.
    explicit Executor(Database& databaseInstance)
        : database(databaseInstance) {}

    // Dispatches a parsed statement to the correct operation.
    void execute(const Statement& statement) {
        switch (statement.type) {
            case StatementType::CREATE_TABLE:
                executeCreate(statement);
                break;

            case StatementType::INSERT:
                executeInsert(statement);
                break;

            case StatementType::SELECT:
                executeSelect(statement);
                break;

            case StatementType::DELETE:
                executeDelete(statement);
                break;

            default:
                throw runtime_error("Unsupported statement type");
        }
    }
};
