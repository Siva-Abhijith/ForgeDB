
#pragma once

#include <bits/stdc++.h>

using namespace std;

// Stores the page IDs owned by one table.
struct TableInfo {
    string name;
    vector<uint32_t> pageIds;
};

class Catalog {
private:
    string filename;

    // Stores all registered tables.
    unordered_map<string, TableInfo> tables;

    // Validates table names.
    bool isValidTableName(const string& name) const {
        if (name.empty()) return false;

        if (!isalpha(static_cast<unsigned char>(name[0])) &&
            name[0] != '_') {
            return false;
        }

        for (char ch : name) {
            if (!isalnum(static_cast<unsigned char>(ch)) &&
                ch != '_') {
                return false;
            }
        }

        return true;
    }

    // Saves the catalog using a temporary file.
    void save() const {
        string temporaryFile = filename + ".tmp";

        ofstream file(temporaryFile, ios::trunc);

        if (!file.is_open()) {
            throw runtime_error("Could not open catalog file");
        }

        file << tables.size() << '\n';

        for (const auto& entry : tables) {
            const TableInfo& info = entry.second;

            file << info.name << ' ' << info.pageIds.size();

            for (uint32_t pageId : info.pageIds) {
                file << ' ' << pageId;
            }

            file << '\n';
        }

        file.flush();

        if (!file) {
            throw runtime_error("Failed to save catalog");
        }

        file.close();

        if (rename(temporaryFile.c_str(), filename.c_str()) != 0) {
            throw runtime_error("Could not replace catalog file");
        }
    }

public:
    explicit Catalog(const string& catalogFile = "catalog.fdb")
        : filename(catalogFile) {

        ifstream file(filename);

        if (!file.is_open()) return;

        size_t tableCount;

        if (!(file >> tableCount)) {
            throw runtime_error("Invalid catalog header");
        }

        for (size_t i = 0; i < tableCount; i++) {
            TableInfo info;
            size_t pageCount;

            if (!(file >> info.name >> pageCount)) {
                throw runtime_error("Corrupted catalog entry");
            }

            if (!isValidTableName(info.name) || pageCount == 0) {
                throw runtime_error("Invalid table metadata");
            }

            set<uint32_t> localPageIds;

            for (size_t j = 0; j < pageCount; j++) {
                uint32_t pageId;

                if (!(file >> pageId)) {
                    throw runtime_error("Invalid page ID");
                }

                // A table cannot claim the same page twice.
                if (!localPageIds.insert(pageId).second) {
                    throw runtime_error("Duplicate page ID");
                }

                info.pageIds.push_back(pageId);
            }

            if (tables.count(info.name)) {
                throw runtime_error("Duplicate table name");
            }

            tables.emplace(info.name, move(info));
        }

        // Ensure that no page belongs to multiple tables.
        set<uint32_t> allPageIds;

        for (const auto& entry : tables) {
            for (uint32_t pageId : entry.second.pageIds) {
                if (!allPageIds.insert(pageId).second) {
                    throw runtime_error("Page shared by multiple tables");
                }
            }
        }

        string extraData;

        if (file >> extraData) {
            throw runtime_error("Unexpected data in catalog");
        }
    }

    // Finds the next unused page ID.
    uint32_t allocatePageId(uint32_t diskPageCount) const {
        uint32_t nextPageId = diskPageCount;

        // Check every page already registered in the catalog.
        for (const auto& entry : tables) {
            for (uint32_t pageId : entry.second.pageIds) {
                if (pageId == UINT32_MAX) {
                    throw runtime_error("Disk page ID limit reached");
                }

                nextPageId = max(nextPageId, pageId + 1);
            }
        }

        return nextPageId;
    }

    // Registers a new table with its initial page.
    bool createTable(const string& name, uint32_t firstPageId) {
        if (!isValidTableName(name)) {
            throw runtime_error("Invalid table name");
        }

        if (tables.count(name)) return false;

        // Reject a page that is already owned by another table.
        for (const auto& entry : tables) {
            for (uint32_t pageId : entry.second.pageIds) {
                if (pageId == firstPageId) {
                    throw runtime_error("Disk page is already allocated");
                }
            }
        }

        TableInfo info;
        info.name = name;
        info.pageIds.push_back(firstPageId);

        tables.emplace(name, info);

        try {
            save();
        }
        catch (...) {
            tables.erase(name);
            throw;
        }

        return true;
    }

    // Adds a new page to an existing table.
    bool addPage(const string& name, uint32_t pageId) {
        auto it = tables.find(name);

        if (it == tables.end()) return false;

        // Ensure that the page is not already allocated.
        for (const auto& entry : tables) {
            for (uint32_t existingId : entry.second.pageIds) {
                if (existingId == pageId) {
                    throw runtime_error("Disk page is already allocated");
                }
            }
        }

        it->second.pageIds.push_back(pageId);

        try {
            save();
        }
        catch (...) {
            it->second.pageIds.pop_back();
            throw;
        }

        return true;
    }

    // Retrieves the metadata of a table.
    bool getTable(const string& name, TableInfo& result) const {
        auto it = tables.find(name);

        if (it == tables.end()) return false;

        result = it->second;
        return true;
    }

    // Checks whether a table exists.
    bool tableExists(const string& name) const {
        return tables.count(name) != 0;
    }

    // Returns the number of registered tables.
    size_t getTableCount() const {
        return tables.size();
    }

    // Displays all tables and their page IDs.
    void listTables() const {
        for (const auto& entry : tables) {
            cout << entry.first << " | Pages: ";

            for (uint32_t pageId : entry.second.pageIds) {
                cout << pageId << ' ';
            }

            cout << '\n';
        }

        cout << "Total tables: " << tables.size() << '\n';
    }
};
