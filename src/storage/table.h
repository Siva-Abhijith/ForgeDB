
#pragma once

#include <bits/stdc++.h>
#include "page.h"
#include "disk_manager.h"

using namespace std;

class Table {
private:
    DiskManager& db;

    int nextId = 1;

    // Stores the path of this table's ID counter.
    string nextIdFile;

    // Stores loaded pages and their corresponding disk page IDs.
    vector<Page> pages;
    vector<uint32_t> pageIds;

    // Saves the next available record ID.
    void saveNextId(int id) {
        ofstream file(nextIdFile, ios::trunc);

        if (!file.is_open()) {
            throw runtime_error("Could not save next ID");
        }

        file << id << '\n';
        file.flush();

        if (!file) {
            throw runtime_error("Failed to write next ID");
        }
    }

    // Loads the saved next record ID.
    bool loadNextId(int& id) {
        ifstream file(nextIdFile);

        if (!file.is_open()) {
            return false;
        }

        int storedId;

        if (!(file >> storedId) || storedId < 1) {
            throw runtime_error("Invalid next ID file");
        }

        id = storedId;
        return true;
    }

    // Checks whether a record ID already exists.
    bool idExists(int id) const {
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount; i++) {

                if (currentPage.readRecord(i, record) &&
                    record.id == id) {
                    return true;
                }
            }
        }

        return false;
    }

public:

    // Loads existing pages and restores the next record ID.
    Table(
        DiskManager& database,
        uint32_t id = 1,
        const string& counterFile = "next_id.txt"
    ) : db(database), nextIdFile(counterFile) {

        uint32_t diskPageCount = db.getPageCount();

        pages.clear();
        pageIds.clear();

        // Load every existing table page from disk.
        for (uint32_t currentPageId = id;
             currentPageId < diskPageCount;
             currentPageId++) {

            PageBuffer buffer{};

            db.readPage(currentPageId, buffer.data());

            Page loadedPage;

            if (!deserializePage(buffer, loadedPage)) {
                throw runtime_error("Invalid page data found on disk");
            }

            pages.push_back(loadedPage);
            pageIds.push_back(currentPageId);
        }

        // Create an empty page if the table has no pages yet.
        if (pages.empty()) {
            pages.push_back(Page());
            pageIds.push_back(id);
        }

        // Find the highest existing record ID.
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++) {

                if (currentPage.readRecord(i, record) &&
                    record.id >= nextId) {

                    if (record.id < INT_MAX) {
                        nextId = record.id + 1;
                    } else {
                        nextId = INT_MAX;
                    }
                }
            }
        }

        // Restore the saved ID counter if it is ahead.
        int storedNextId;

        if (loadNextId(storedNextId)) {
            if (storedNextId > nextId) {
                nextId = storedNextId;
            }
        } else {
            saveNextId(nextId);
        }

        // Avoid reusing an ID that already exists.
        while (nextId < INT_MAX && idExists(nextId)) {
            nextId++;
        }
    }

    // Inserts a record into the first page with available space.
    bool insertRecord(const string& name, int& assignedId) {

        if (nextId == INT_MAX) {
            return false;
        }

        // Find an unused ID.
        while (idExists(nextId)) {
            if (nextId == INT_MAX - 1) {
                return false;
            }

            nextId++;
        }

        // Find a page with free space.
        size_t targetIndex = pages.size();

        for (size_t i = 0; i < pages.size(); i++) {
            if (pages[i].header.recordCount < MAX_RECORDS) {
                targetIndex = i;
                break;
            }
        }

        bool creatingNewPage = (targetIndex == pages.size());

        Page updatedPage;
        uint32_t targetPageId;

        if (creatingNewPage) {
            updatedPage = Page();

            targetPageId = db.getPageCount();

            // Prevent reuse of an existing page ID.
            if (!pageIds.empty() &&
                targetPageId <= pageIds.back()) {

                targetPageId = pageIds.back() + 1;
            }
        } else {
            updatedPage = pages[targetIndex];
            targetPageId = pageIds[targetIndex];
        }

        int idToInsert = nextId;

        if (!updatedPage.insertRecord(idToInsert, name.c_str())) {
            return false;
        }

        // Save the next ID before writing the page.
        saveNextId(idToInsert + 1);

        nextId = idToInsert + 1;

        // Persist the updated page.
        PageBuffer buffer = serializePage(updatedPage);

        db.writePage(targetPageId, buffer.data());

        // Update the in-memory table only after the disk write succeeds.
        if (creatingNewPage) {
            pages.push_back(updatedPage);
            pageIds.push_back(targetPageId);
        } else {
            pages[targetIndex] = updatedPage;
        }

        assignedId = idToInsert;

        return true;
    }

    // Displays every record sorted by ID.
    void printAll() const {

        vector<Record> sortedRecords;
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++) {

                if (currentPage.readRecord(i, record)) {
                    sortedRecords.push_back(record);
                }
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

    // Finds a record by its ID.
    bool findRecord(int id, Record& result) const {

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++) {

                if (currentPage.readRecord(i, result) &&
                    result.id == id) {
                    return true;
                }
            }
        }

        return false;
    }

    // Deletes a record and rewrites its page without that record.
    bool deleteRecord(int id) {

        for (size_t pageIndex = 0;
             pageIndex < pages.size();
             pageIndex++) {

            Page updatedPage;
            Record record;
            bool found = false;

            for (uint32_t i = 0;
                 i < pages[pageIndex].header.recordCount;
                 i++) {

                if (!pages[pageIndex].readRecord(i, record)) {
                    continue;
                }

                if (record.id == id) {
                    found = true;
                    continue;
                }

                updatedPage.insertRecord(record.id, record.name);
            }

            if (!found) {
                continue;
            }

            PageBuffer buffer = serializePage(updatedPage);

            db.writePage(pageIds[pageIndex], buffer.data());

            pages[pageIndex] = updatedPage;

            return true;
        }

        return false;
    }

    // Reports how many pages this table currently uses.
    size_t getPageCount() const {
        return pages.size();
    }

    // Reports how many records are currently stored.
    size_t getRecordCount() const {

        size_t total = 0;

        for (const Page& currentPage : pages) {
            total += currentPage.header.recordCount;
        }

        return total;
    }
};
