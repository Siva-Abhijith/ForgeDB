
#pragma once
#include <bits/stdc++.h>

#include "page.h"
#include "disk_manager.h"

using namespace std;

class Table {
private:
    DiskManager& db;
    Page page;
    uint32_t pageId;
    int nextId = 1;

    // reads counter from disk
    void saveNextId(int id) {
        ofstream file("next_id.txt", ios::trunc);
    
        if (!file.is_open()) {
            throw runtime_error("Could not save next ID");
        }
    
        file << id << '\n';
        file.flush();
    
        if (!file) {
            throw runtime_error("Failed to write next ID");
        }
    }
    
    //saves the counter so it survives program restarts.
    bool loadNextId(int& id) {
        ifstream file("next_id.txt");
    
        if (!file.is_open()) {
            return false;
        }
    
        int storedId;
    
        if (!(file >> storedId) || storedId < 1) {
            throw runtime_error("Invalid next_id.txt");
        }
    
        id = storedId;
        return true;
    }

    bool idExists(int id) {
        Record record;

        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (page.readRecord(i, record) && record.id == id) {
                return true;
            }
        }

        return false;
    }

public:
    Table(DiskManager& database, uint32_t id = 1)
        : db(database), pageId(id) {
        PageBuffer buffer{};

        try {
            db.readPage(pageId, buffer.data());

            Page loadedPage;
            if (deserializePage(buffer, loadedPage)) {
                page = loadedPage;
            }
        }
        catch (const exception&) {
            page = Page();
        }

        Record record;

        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (page.readRecord(i, record) && record.id >= nextId) {
                if (record.id < INT_MAX) {
                    nextId = record.id + 1;
                } else {
                    nextId = INT_MAX;
                }
            }
        }

        int storedNextId;

        if (loadNextId(storedNextId)) {
            if (storedNextId > nextId) {
                nextId = storedNextId;
            }
        } else {
            saveNextId(nextId);
        }

        while (nextId < INT_MAX && idExists(nextId)) {
            nextId++;
        }
    }

    bool insertRecord(const string& name, int& assignedId) {
        if (page.header.recordCount >= MAX_RECORDS) {
            return false;
        }

        while (idExists(nextId)) {
            if (nextId == INT_MAX) {
                return false;
            }
            nextId++;
        }

        Page updatedPage = page;

        if (!updatedPage.insertRecord(nextId, name.c_str())) {
            return false;
        }

        if (nextId == INT_MAX) {
            return false;
        }

        int idToInsert = nextId;
        int followingId = idToInsert + 1;

        // Save the counter first. If the page write fails,
        // the ID may be skipped, but it will not be reused.
        saveNextId(followingId);
        nextId = followingId;

        PageBuffer buffer = serializePage(updatedPage);
        db.writePage(pageId, buffer.data());

        page = updatedPage;
        assignedId = idToInsert;

        return true;
   }

    
    void printAll() {
        vector<Record> sortedRecords;
        Record record;

        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (page.readRecord(i, record)) {
                sortedRecords.push_back(record);
            }
        }

        sort(
            sortedRecords.begin(),
            sortedRecords.end(),
            [](const Record& a, const Record& b) {
                return a.id < b.id;
            }
        );

        for (const Record& item : sortedRecords) {
            cout << item.id << " - " << item.name << '\n';
        }

        cout << "Total records: " << sortedRecords.size() << '\n';
    }


    void removeDuplicateIds() {
        Page cleanedPage;
        Record record;

        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (!page.readRecord(i, record)) {
                continue;
            }

            bool duplicate = false;

            for (uint32_t j = 0; j < cleanedPage.header.recordCount; j++) {
                Record existing;

                if (cleanedPage.readRecord(j, existing) &&
                    existing.id == record.id) {
                    duplicate = true;
                    break;
                }
            }

            if (!duplicate) {
                cleanedPage.insertRecord(record.id, record.name);
            }
        }

        PageBuffer buffer = serializePage(cleanedPage);
        db.writePage(pageId, buffer.data());

        page = cleanedPage;

        cout << "Duplicate IDs removed.\n";
    }
    
    bool findRecord(int id, Record& result) {
        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (page.readRecord(i, result) && result.id == id) {
                return true;
            }
        }

        return false;
    }
    
    bool deleteRecord(int id) {
        Page updatedPage;
        Record record;
        bool found = false;

        for (uint32_t i = 0; i < page.header.recordCount; i++) {
            if (!page.readRecord(i, record)) {
                continue;
            }

            if (record.id == id) {
                found = true;
                continue;
            }

            if (!updatedPage.insertRecord(record.id, record.name)) {
                return false;
            }
        }

        if (!found) {
            return false;
        }

        PageBuffer buffer = serializePage(updatedPage);
        db.writePage(pageId, buffer.data());

        page = updatedPage;
        return true;
    }

};
