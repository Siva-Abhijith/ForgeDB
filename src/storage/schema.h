
#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>
#include <cctype>
#include <cstddef>

// Data types supported by ForgeDB.
enum class ColumnType : uint32_t {
    INT64 = 1,
    TEXT = 2
};

// Describes one column in a table.
struct ColumnDefinition {
    std::string name;
    ColumnType type = ColumnType::TEXT;
    bool isPrimaryKey = false;
};

// Describes the schema belonging to one table.
struct TableSchema {
    std::vector<ColumnDefinition> columns;

    // Returns the index of the primary-key column.
    // Returns -1 if the table has no primary key.
    int getPrimaryKeyIndex() const {
        for (size_t i = 0; i < columns.size(); i++) {
            if (columns[i].isPrimaryKey) {
                return static_cast<int>(i);
            }
        }

        return -1;
    }

    // Validates column names and primary-key rules.
    bool isValid(std::string& error) const {
        if (columns.empty()) {
            error = "A table must have at least one column";
            return false;
        }

        bool foundPrimaryKey = false;

        for (size_t i = 0; i < columns.size(); i++) {
            const ColumnDefinition& column = columns[i];

            if (column.name.empty()) {
                error = "Column name cannot be empty";
                return false;
            }

            // Column names must start with a letter or underscore.
            if (!std::isalpha(
                    static_cast<unsigned char>(column.name[0])) &&
                column.name[0] != '_') {
                error = "Invalid column name: " + column.name;
                return false;
            }

            for (char ch : column.name) {
                if (!std::isalnum(static_cast<unsigned char>(ch)) &&
                    ch != '_') {
                    error = "Invalid column name: " + column.name;
                    return false;
                }
            }

            // Column names are case-insensitive in this initial version.
            for (size_t j = 0; j < i; j++) {
                std::string first = columns[j].name;
                std::string second = column.name;

                for (char& ch : first) {
                    ch = static_cast<char>(
                        std::tolower(static_cast<unsigned char>(ch))
                    );
                }

                for (char& ch : second) {
                    ch = static_cast<char>(
                        std::tolower(static_cast<unsigned char>(ch))
                    );
                }

                if (first == second) {
                    error = "Duplicate column name: " + column.name;
                    return false;
                }
            }

            if (column.type != ColumnType::INT64 &&
                column.type != ColumnType::TEXT) {
                error = "Unsupported column type";
                return false;
            }

            if (column.isPrimaryKey) {
                if (foundPrimaryKey) {
                    error = "A table can have only one primary key";
                    return false;
                }

                if (column.type != ColumnType::INT64) {
                    error = "Primary key must use INT64";
                    return false;
                }

                foundPrimaryKey = true;
            }
        }

        error.clear();
        return true;
    }
};
