
#pragma once

#include <bits/stdc++.h>

#include "storage/database.h"
#include "storage/indexed_table.h"
#include "sql/parser.h"

using namespace std;

// Executes parsed SQL statements using ForgeDB storage.
class Executor {
private:
    Database& database;

    // Output destination can be the terminal or a string stream.
    ostream& output;

    // Generates a deterministic index ID from the table name.
    uint32_t getIndexId(const string& tableName) const {
        uint32_t hash = 2166136261u;

        for (unsigned char ch : tableName) {
            hash ^= ch;
            hash *= 16777619u;
        }

        return hash == 0 ? 1 : hash;
    }

    // Retrieves table metadata using the Catalog API.
    bool getTableInfo(
        const string& tableName,
        TableInfo& info
    ) const {
        return database.getCatalog().getTable(tableName, info);
    }

    // Returns true only when the table has a typed schema.
    bool isTypedTable(const string& tableName) const {
        TableInfo info;

        return getTableInfo(tableName, info) &&
               !info.schema.columns.empty();
    }

    // Converts parsed columns into storage schema definitions.
    TableSchema convertSchema(const Statement& statement) {
        TableSchema schema;

        for (const auto& parsedColumn : statement.columns) {
            ColumnDefinition column;

            column.name = parsedColumn.name;

            if (parsedColumn.type == ParsedColumnType::INT64) {
                column.type = ColumnType::INT64;
            }
            else {
                column.type = ColumnType::TEXT;
            }

            column.isPrimaryKey = parsedColumn.isPrimaryKey;
            schema.columns.push_back(column);
        }

        return schema;
    }

    // Converts parsed SQL values into storage values.
    Row convertRow(const Statement& statement) {
        Row row;

        for (const auto& value : statement.values) {
            if (holds_alternative<int64_t>(value)) {
                row.push_back(get<int64_t>(value));
            }
            else {
                row.push_back(get<string>(value));
            }
        }

        return row;
    }

    // Opens a typed table and its persistent primary-key index.
    unique_ptr<IndexedTable> openIndexedTable(
        const string& tableName,
        unique_ptr<Table>& table
    ) {
        table = database.openTable(tableName);

        return make_unique<IndexedTable>(
            *table,
            database.getCatalog(),
            database.getPageAllocator(),
            database.getBufferPoolManager(),
            getIndexId(tableName),
            &database.getTransactionManager()
        );
    }

    // Executes CREATE TABLE.
    void executeCreate(const Statement& statement) {
        if (!statement.hasTypedSchema) {
            bool created = database.createTable(statement.tableName);

            if (!created) {
                output << "Table already exists: "
                       << statement.tableName << '\n';
                return;
            }

            output << "Table created: "
                   << statement.tableName << '\n';
            return;
        }

        TableSchema schema = convertSchema(statement);

        if (!database.createTable(statement.tableName, schema)) {
            output << "Table already exists: "
                   << statement.tableName << '\n';
            return;
        }

        // Opening the indexed table initializes its primary-key index.
        unique_ptr<Table> table;

        auto indexed = openIndexedTable(
            statement.tableName,
            table
        );

        indexed->flush();
        database.flushAll();

        output << "Typed table created: "
               << statement.tableName << '\n';
        output << "Primary-key index initialized.\n";
    }

    // Executes INSERT INTO for typed tables.
    void executeTypedInsert(const Statement& statement) {
        TableInfo info;

        if (!getTableInfo(statement.tableName, info)) {
            throw runtime_error("Table metadata not found");
        }

        Row row = convertRow(statement);

        if (row.size() != info.schema.columns.size()) {
            throw runtime_error(
                "INSERT value count does not match table schema"
            );
        }

        int primaryKeyIndex = info.schema.getPrimaryKeyIndex();

        if (primaryKeyIndex < 0) {
            throw runtime_error("Table has no primary key");
        }

        if (!holds_alternative<int64_t>(
                row[static_cast<size_t>(primaryKeyIndex)])) {
            throw runtime_error("Primary key must be an INT64 value");
        }

        int64_t primaryKey =
            get<int64_t>(row[static_cast<size_t>(primaryKeyIndex)]);

        unique_ptr<Table> table;

        auto indexed = openIndexedTable(
            statement.tableName,
            table
        );

        string error;

        if (!indexed->insert(primaryKey, row, error)) {
            throw runtime_error("Indexed insertion failed: " + error);
        }

        indexed->flush();
        database.flushAll();

        output << "Record inserted successfully.\n";
        output << "Primary key: " << primaryKey << '\n';
    }

    // Executes INSERT INTO for legacy tables.
    void executeLegacyInsert(const Statement& statement) {
        auto table = database.openTable(statement.tableName);

        if (statement.values.size() != 1 ||
            !holds_alternative<string>(statement.values[0])) {
            throw runtime_error(
                "Legacy tables accept one TEXT value per INSERT"
            );
        }

        string name = get<string>(statement.values[0]);
        int assignedId = -1;

        if (!table->insertRecord(name, assignedId)) {
            throw runtime_error("Could not insert record");
        }

        output << "Record inserted successfully.\n";
        output << "Generated ID: " << assignedId << '\n';
    }

    // Executes INSERT INTO.
    void executeInsert(const Statement& statement) {
        if (isTypedTable(statement.tableName)) {
            executeTypedInsert(statement);
        }
        else {
            executeLegacyInsert(statement);
        }
    }

    // Executes SELECT * FROM.
    void executeSelect(const Statement& statement) {
        // Only typed tables use the primary-key index.
        if (isTypedTable(statement.tableName)) {
            TableInfo info;

            if (!getTableInfo(statement.tableName, info)) {
                throw runtime_error("Table metadata not found");
            }

            if (!statement.hasWhere) {
                unique_ptr<Table> table = database.openTable(statement.tableName);
                vector<Row> rows;
                string error;

                if (!table->scanRows(rows, error)) {
                    throw runtime_error("Could not scan typed table: " + error);
                }

                if (rows.empty()) {
                    output << "No records found.\n";
                    return;
                }

                for (size_t column = 0; column < info.schema.columns.size(); column++) {
                    if (column != 0) output << " | ";
                    output << info.schema.columns[column].name;
                }
                output << '\n';

                for (const Row& row : rows) {
                    for (size_t column = 0; column < row.size(); column++) {
                        if (column != 0) output << " | ";
                        if (holds_alternative<int64_t>(row[column])) {
                            output << get<int64_t>(row[column]);
                        } else {
                            output << get<string>(row[column]);
                        }
                    }
                    output << '\n';
                }
                output << "Total records: " << rows.size() << '\n';
                return;
            }

            int primaryKeyIndex = info.schema.getPrimaryKeyIndex();

            if (primaryKeyIndex < 0) {
                throw runtime_error("Table has no primary key");
            }

            if (statement.columnName !=
                info.schema.columns[
                    static_cast<size_t>(primaryKeyIndex)
                ].name) {
                throw runtime_error(
                    "Only primary-key WHERE conditions are supported"
                );
            }

            unique_ptr<Table> table;

            auto indexed = openIndexedTable(
                statement.tableName,
                table
            );

            Row result;
            string error;

            if (!indexed->search(statement.int64Value, result, error)) {
                output << "No matching record found.\n";
                return;
            }

            output << "Record found:\n";

            for (size_t i = 0; i < info.schema.columns.size(); i++) {
                output << info.schema.columns[i].name << ": ";

                if (holds_alternative<int64_t>(result[i])) {
                    output << get<int64_t>(result[i]);
                }
                else {
                    output << get<string>(result[i]);
                }

                output << '\n';
            }

            return;
        }

        // Preserve the original legacy SELECT behavior.
        auto table = database.openTable(statement.tableName);

        if (statement.hasWhere) {
            if (statement.columnName != "id") {
                throw runtime_error("Only WHERE id is supported");
            }

            Record result;

            if (table->findRecord(statement.numberValue, result)) {
                output << "ID: " << result.id
                       << " | Name: " << result.name << '\n';
            }
            else {
                output << "No matching record found.\n";
            }

            return;
        }

        // Send legacy table output to the configured executor stream.
        table->printAll(output);
    }

    // Executes DELETE FROM.
    void executeDelete(const Statement& statement) {
        if (!statement.hasWhere) {
            throw runtime_error(
                "DELETE requires a WHERE primary-key condition"
            );
        }

        // Only typed tables use indexed deletion.
        if (isTypedTable(statement.tableName)) {
            TableInfo info;

            if (!getTableInfo(statement.tableName, info)) {
                throw runtime_error("Table metadata not found");
            }

            int primaryKeyIndex = info.schema.getPrimaryKeyIndex();

            if (primaryKeyIndex < 0) {
                throw runtime_error("Table has no primary key");
            }

            if (statement.columnName !=
                info.schema.columns[
                    static_cast<size_t>(primaryKeyIndex)
                ].name) {
                throw runtime_error(
                    "Only primary-key WHERE conditions are supported"
                );
            }

            unique_ptr<Table> table;

            auto indexed = openIndexedTable(
                statement.tableName,
                table
            );

            string error;

            if (!indexed->erase(statement.int64Value, error)) {
                output << "No matching record found.\n";
                return;
            }

            indexed->flush();
            database.flushAll();

            output << "Record deleted successfully.\n";
            return;
        }

        // Preserve the original legacy DELETE behavior.
        if (statement.columnName != "id") {
            throw runtime_error("Only WHERE id is supported");
        }

        auto table = database.openTable(statement.tableName);

        if (table->deleteRecord(statement.numberValue)) {
            output << "Record deleted successfully.\n";
        }
        else {
            output << "No matching record found.\n";
        }
    }

    // Executes a single-column UPDATE on a typed table.
    void executeUpdate(const Statement& statement) {
        if (!isTypedTable(statement.tableName)) {
            throw runtime_error("UPDATE currently requires a typed table");
        }
        if (!statement.hasWhere) {
            throw runtime_error("UPDATE requires a primary-key WHERE condition");
        }

        TableInfo info;
        if (!getTableInfo(statement.tableName, info)) {
            throw runtime_error("Table metadata not found");
        }

        const int primaryKeyIndex = info.schema.getPrimaryKeyIndex();
        if (primaryKeyIndex < 0 ||
            statement.columnName != info.schema.columns[
                static_cast<size_t>(primaryKeyIndex)].name) {
            throw runtime_error("UPDATE WHERE must use the primary-key column");
        }

        size_t assignmentIndex = info.schema.columns.size();
        for (size_t i = 0; i < info.schema.columns.size(); i++) {
            if (info.schema.columns[i].name == statement.assignmentColumnName) {
                assignmentIndex = i;
                break;
            }
        }
        if (assignmentIndex == info.schema.columns.size()) {
            throw runtime_error("Unknown column: " + statement.assignmentColumnName);
        }
        if (static_cast<int>(assignmentIndex) == primaryKeyIndex) {
            throw runtime_error("UPDATE cannot change the primary key");
        }

        const ColumnType columnType = info.schema.columns[assignmentIndex].type;
        const bool valueIsInteger = holds_alternative<int64_t>(statement.assignmentValue);
        if ((columnType == ColumnType::INT64) != valueIsInteger) {
            throw runtime_error("UPDATE value type does not match column type");
        }

        unique_ptr<Table> table;
        auto indexed = openIndexedTable(statement.tableName, table);
        Row row;
        string error;
        if (!indexed->search(statement.int64Value, row, error)) {
            output << "No matching record found.\n";
            return;
        }

        row[assignmentIndex] = statement.assignmentValue;
        if (!indexed->update(statement.int64Value, row, error)) {
            throw runtime_error("Update failed: " + error);
        }

        indexed->flush();
        database.flushAll();
        output << "Record updated successfully.\n";
    }

public:
    // Existing callers continue using standard terminal output.
    explicit Executor(Database& databaseInstance)
        : database(databaseInstance),
          output(cout) {}

    // Allows callers to select a different output destination.
    Executor(Database& databaseInstance, ostream& outputStream)
        : database(databaseInstance),
          output(outputStream) {}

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

            case StatementType::UPDATE:
                executeUpdate(statement);
                break;

            default:
                throw runtime_error("Unsupported statement type");
        }
    }
};
