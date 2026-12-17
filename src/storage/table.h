
#pragma once

#include <bits/stdc++.h>
#include "page.h"
#include "disk_manager.h"
#include "catalog.h"
#include "page_allocator.h"

using namespace std;

class Table {
private:
    DiskManager& db;
    Catalog& catalog;
    PageAllocator& pageAllocator;

    string tableName;
    string nextIdFile;

    int nextId = 1;

    vector<Page> pages;
    vector<uint32_t> pageIds;

    // Saves the next available record ID.
    void saveNextId(int id) {
        string temporaryFile = nextIdFile + ".tmp";

        ofstream file(temporaryFile, ios::trunc);

        if (!file.is_open()) {
            throw runtime_error("Could not save next ID");
        }

        file << id << '\n';
        file.flush();

        if (!file) {
            throw runtime_error("Failed to write next ID");
        }

        file.close();

        if (rename(temporaryFile.c_str(), nextIdFile.c_str()) != 0) {
            throw runtime_error("Could not replace ID counter file");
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

    // Checks whether a live record with this ID exists.
    bool idExists(int id) const {
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, record) &&
                    record.id == id) {
                    return true;
                }
            }
        }

        return false;
    }

    // Loads only the pages assigned to this table.
    void loadPages() {
        TableInfo info;

        if (!catalog.getTable(tableName, info)) {
            throw runtime_error("Table does not exist: " + tableName);
        }

        pages.clear();
        pageIds = info.pageIds;

        uint32_t diskPageCount = db.getPageCount();

        for (uint32_t pageId : pageIds) {
            if (pageId >= diskPageCount) {
                throw runtime_error("Table references a missing disk page");
            }

            PageBuffer buffer{};

            db.readPage(pageId, buffer.data());

            Page loadedPage;

            if (!deserializePage(buffer, loadedPage)) {
                throw runtime_error("Invalid page data found on disk");
            }

            pages.push_back(loadedPage);
        }

        if (pages.empty()) {
            throw runtime_error("Table has no allocated pages");
        }
    }

    // Restores the next available record ID.
    void restoreNextId() {
        int highestNextId = 1;
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, record)) {
                    if (record.id == INT_MAX) {
                        highestNextId = INT_MAX;
                    }
                    else if (record.id >= highestNextId) {
                        highestNextId = record.id + 1;
                    }
                }
            }
        }

        int storedNextId;

        if (loadNextId(storedNextId)) {
            nextId = max(highestNextId, storedNextId);
        }
        else {
            nextId = highestNextId;
            saveNextId(nextId);
        }

        // Avoid reusing an ID already present in the table.
        while (nextId < INT_MAX && idExists(nextId)) {
            nextId++;
        }
    }

public:
    // Opens an existing table using the shared page allocator.
    Table(
        DiskManager& database,
        Catalog& databaseCatalog,
        PageAllocator& allocator,
        const string& name,
        const string& counterFile
    )
        : db(database),
          catalog(databaseCatalog),
          pageAllocator(allocator),
          tableName(name),
          nextIdFile(counterFile) {

        loadPages();
        restoreNextId();
    }

    // Inserts a record into an available page.
    bool insertRecord(const string& name, int& assignedId) {
        if (nextId == INT_MAX) {
            return false;
        }

        while (idExists(nextId)) {
            if (nextId == INT_MAX - 1) {
                return false;
            }

            nextId++;
        }

        // Find the first page with an unused slot.
        size_t targetIndex = pages.size();

        for (size_t i = 0; i < pages.size(); i++) {
            if (pages[i].hasFreeSlot()) {
                targetIndex = i;
                break;
            }
        }

        bool creatingNewPage = (targetIndex == pages.size());

        Page updatedPage;
        uint32_t targetPageId;

        if (creatingNewPage) {
            // Reserve a unique page through the shared allocator.
            targetPageId = pageAllocator.allocatePage();
        }
        else {
            updatedPage = pages[targetIndex];
            targetPageId = pageIds[targetIndex];
        }

        int idToInsert = nextId;

        if (!updatedPage.insertRecord(idToInsert, name.c_str())) {
            return false;
        }

        // Persist the new page contents first.
        PageBuffer buffer = serializePage(updatedPage);
        db.writePage(targetPageId, buffer.data());

        // Register the page only after its contents are written.
        if (creatingNewPage) {
            if (!catalog.addPage(tableName, targetPageId)) {
                throw runtime_error("Could not register new table page");
            }

            pages.push_back(updatedPage);
            pageIds.push_back(targetPageId);
        }
        else {
            pages[targetIndex] = updatedPage;
        }

        // Save the next ID after the record has been persisted.
        if (idToInsert == INT_MAX - 1) {
            nextId = INT_MAX;
        }
        else {
            nextId = idToInsert + 1;
        }

        saveNextId(nextId);

        assignedId = idToInsert;

        return true;
    }

    // Prints all live records in ascending ID order.
    void printAll() const {
        vector<Record> records;
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, record)) {
                    records.push_back(record);
                }
            }
        }

        sort(
            records.begin(),
            records.end(),
            [](const Record& a, const Record& b) {
                return a.id < b.id;
            }
        );

        for (const Record& item : records) {
            cout << item.id << " - " << item.name << '\n';
        }

        cout << "Total records: " << records.size() << '\n';
    }

    // Searches for a live record by ID.
    bool findRecord(int id, Record& result) const {
        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, result) &&
                    result.id == id) {
                    return true;
                }
            }
        }

        return false;
    }

    // Finds the stable page ID and slot for a record.
    // These values can later be stored in the B+ tree.
    bool findRecordLocation(
        int id,
        uint32_t& pageId,
        uint32_t& slot
    ) const {
        Record record;

        for (size_t pageIndex = 0;
             pageIndex < pages.size();
             pageIndex++) {

            for (uint32_t i = 0;
                 i < pages[pageIndex].getSlotCount(); i++) {

                if (pages[pageIndex].readRecord(i, record) &&
                    record.id == id) {

                    pageId = pageIds[pageIndex];
                    slot = i;

                    return true;
                }
            }
        }

        return false;
    }

    // Deletes a record by marking its slot empty.
    // Other records never move, preserving their locations.
    bool deleteRecord(int id) {
        for (size_t pageIndex = 0;
             pageIndex < pages.size();
             pageIndex++) {

            Page updatedPage = pages[pageIndex];
            Record record;

            for (uint32_t i = 0;
                 i < updatedPage.getSlotCount(); i++) {

                if (!updatedPage.readRecord(i, record)) {
                    continue;
                }

                if (record.id == id) {
                    // Mark the slot empty without shifting records.
                    if (!updatedPage.deleteRecord(i)) {
                        return false;
                    }

                    // Persist the changed page.
                    PageBuffer buffer = serializePage(updatedPage);

                    db.writePage(pageIds[pageIndex], buffer.data());

                    pages[pageIndex] = updatedPage;

                    return true;
                }
            }
        }

        return false;
    }

    // Returns the number of pages owned by this table.
    size_t getPageCount() const {
        return pages.size();
    }

    // Returns the number of live records in this table.
    size_t getRecordCount() const {
        size_t total = 0;

        for (const Page& currentPage : pages) {
            total += currentPage.getLiveRecordCount();
        }

        return total;
    }

    // Returns this table's name.
    string getName() const {
        return tableName;
    }
};
