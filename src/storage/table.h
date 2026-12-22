
#pragma once

#include <bits/stdc++.h>

#include "page.h"
#include "disk_manager.h"
#include "catalog.h"
#include "page_allocator.h"
#include "slotted_page_manager.h"
#include "record_codec.h"
#include "transaction/transaction_manager.h"

using namespace std;

class Table {
private:
    DiskManager& db;
    Catalog& catalog;
    PageAllocator& pageAllocator;

    // Null for tables opened through the legacy constructor.
    SlottedPageManager* slottedPageManager = nullptr;
    TransactionManager* transactionManager = nullptr;
    BufferPoolManager* bufferPool = nullptr;

    string tableName;
    string nextIdFile;

    int nextId = 1;

    // Legacy storage.
    vector<Page> pages;

    // Shared by both legacy and typed tables.
    vector<uint32_t> pageIds;

    // Typed storage metadata.
    TableSchema schema;
    bool typedStorage = false;

    // Saves the next available legacy record ID.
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

    // Loads the saved next legacy record ID.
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

    // Checks whether a legacy record ID already exists.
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

    // Loads the legacy pages belonging to this table.
    void loadLegacyPages() {
        pages.clear();

        uint32_t diskPageCount = db.getPageCount();

        for (uint32_t pageId : pageIds) {
            if (pageId >= diskPageCount) {
                throw runtime_error(
                    "Table references a missing disk page"
                );
            }

            PageBuffer buffer{};
            if (bufferPool != nullptr) {
                PageBuffer* cachedPage = bufferPool->fetchPage(pageId);
                if (cachedPage == nullptr) {
                    throw runtime_error("Could not fetch legacy table page");
                }
                buffer = *cachedPage;
                if (!bufferPool->unpinPage(pageId)) {
                    throw runtime_error("Could not release legacy table page");
                }
            } else {
                db.readPage(pageId, buffer.data());
            }

            Page loadedPage;

            if (!deserializePage(buffer, loadedPage)) {
                throw runtime_error(
                    "Invalid legacy page data found on disk"
                );
            }

            pages.push_back(loadedPage);
        }

        if (pages.empty()) {
            throw runtime_error("Table has no allocated pages");
        }
    }

    // Validates all persistent slotted pages belonging to this table.
    void validateTypedPages() {
        if (slottedPageManager == nullptr) {
            throw runtime_error(
                "Typed table requires a SlottedPageManager"
            );
        }

        if (pageIds.empty()) {
            throw runtime_error("Typed table has no allocated pages");
        }

        uint32_t diskPageCount = db.getPageCount();

        for (uint32_t pageId : pageIds) {
            if (pageId >= diskPageCount) {
                throw runtime_error(
                    "Typed table references a missing disk page"
                );
            }

            SlottedPage page;

            if (!slottedPageManager->readPage(pageId, page)) {
                throw runtime_error(
                    "Invalid typed page data found on disk"
                );
            }
        }
    }

    // Loads the table definition and selects its storage format.
    void loadTable() {
        TableInfo info;

        if (!catalog.getTable(tableName, info)) {
            throw runtime_error("Table does not exist: " + tableName);
        }

        pageIds = info.pageIds;
        schema = info.schema;
        typedStorage = !schema.columns.empty();

        if (typedStorage) {
            validateTypedPages();
        } else {
            loadLegacyPages();
            restoreNextId();
        }
    }

    // Restores the next available legacy record ID.
    void restoreNextId() {
        int highestNextId = 1;
        Record record;

        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                 i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, record)) {
                    if (record.id == INT_MAX) {
                        highestNextId = INT_MAX;
                    } else if (record.id >= highestNextId) {
                        highestNextId = record.id + 1;
                    }
                }
            }
        }

        int storedNextId;

        if (loadNextId(storedNextId)) {
            nextId = max(highestNextId, storedNextId);
        } else {
            nextId = highestNextId;
            saveNextId(nextId);
        }

        while (nextId < INT_MAX && idExists(nextId)) {
            nextId++;
        }
    }

    // Persist a complete legacy page image through WAL when transactions
    // are available, retaining direct-write compatibility for standalone users.
    void persistLegacyPage(uint32_t pageId, const PageBuffer& image) {
        if (transactionManager == nullptr) {
            db.writePage(pageId, image.data());
            return;
        }

        auto transaction = transactionManager->beginTransaction();
        try {
            transactionManager->updatePage(
                transaction->getTransactionId(),
                *bufferPool,
                pageId,
                image
            );
            transactionManager->commitTransaction(transaction->getTransactionId());
        } catch (...) {
            try {
                transactionManager->abortTransaction(transaction->getTransactionId());
            } catch (...) {
                // Leave the original exception intact; restart recovery will
                // undo any transaction that could not be fully aborted.
            }
            throw;
        }
    }

    // Checks whether a page belongs to this table.
    bool ownsPage(uint32_t pageId) const {
        return find(pageIds.begin(), pageIds.end(), pageId)
               != pageIds.end();
    }

public:
    // Legacy constructor. Preserves existing tests and callers.
    Table(
        DiskManager& database,
        Catalog& databaseCatalog,
        PageAllocator& allocator,
        const string& name,
        const string& counterFile,
        TransactionManager* transactions = nullptr,
        BufferPoolManager* pool = nullptr
    )
        : db(database),
          catalog(databaseCatalog),
          pageAllocator(allocator),
          transactionManager(transactions),
          bufferPool(pool),
          tableName(name),
          nextIdFile(counterFile) {

        loadTable();
    }

    // Typed constructor. Uses the database's shared page manager.
    Table(
        DiskManager& database,
        Catalog& databaseCatalog,
        PageAllocator& allocator,
        SlottedPageManager& pageManager,
        const string& name,
        const string& counterFile,
        TransactionManager* transactions = nullptr,
        BufferPoolManager* pool = nullptr
    )
        : db(database),
          catalog(databaseCatalog),
          pageAllocator(allocator),
          slottedPageManager(&pageManager),
          transactionManager(transactions),
          bufferPool(pool),
          tableName(name),
          nextIdFile(counterFile) {

        loadTable();
    }

    // Inserts a legacy string record.
    bool insertRecord(const string& name, int& assignedId) {
        if (typedStorage || nextId == INT_MAX) {
            return false;
        }

        while (idExists(nextId)) {
            if (nextId == INT_MAX - 1) {
                return false;
            }

            nextId++;
        }

        size_t targetIndex = pages.size();

        for (size_t i = 0; i < pages.size(); i++) {
            if (pages[i].hasFreeSlot()) {
                targetIndex = i;
                break;
            }
        }

        bool creatingNewPage = targetIndex == pages.size();

        Page updatedPage;
        uint32_t targetPageId;

        if (creatingNewPage) {
            targetPageId = pageAllocator.allocatePage();
        } else {
            updatedPage = pages[targetIndex];
            targetPageId = pageIds[targetIndex];
        }

        int idToInsert = nextId;

        if (!updatedPage.insertRecord(idToInsert, name.c_str())) {
            return false;
        }

        PageBuffer buffer = serializePage(updatedPage);
        persistLegacyPage(targetPageId, buffer);

        if (creatingNewPage) {
            if (!catalog.addPage(tableName, targetPageId)) {
                throw runtime_error("Could not register new table page");
            }

            pages.push_back(updatedPage);
            pageIds.push_back(targetPageId);
        } else {
            pages[targetIndex] = updatedPage;
        }

        nextId = idToInsert + 1;
        saveNextId(nextId);

        assignedId = idToInsert;
        return true;
    }

    // Inserts a typed row and returns its persistent page and slot.
    bool insertRow(
        const Row& row,
        uint32_t& pageId,
        uint32_t& slotId,
        string& error,
        uint64_t transactionId = 0
    ) {
        if (!typedStorage || slottedPageManager == nullptr) {
            error = "Typed insertion requires a typed table";
            return false;
        }

        // Encode and validate the row before touching any page.
        vector<uint8_t> payload;

        if (!encodeRecord(schema, row, payload, error)) {
            return false;
        }

        // Search existing pages for enough free space.
        for (uint32_t existingPageId : pageIds) {
            SlottedPage page;

            if (!slottedPageManager->readPage(existingPageId, page)) {
                error = "Could not read typed data page";
                return false;
            }

            if (!page.canInsert(payload.size())) {
                continue;
            }

            uint32_t insertedSlot = 0;

            if (!slottedPageManager->insertRecord(
                    existingPageId,
                    payload,
                    insertedSlot,
                    transactionId)) {
                error = "Could not insert typed record";
                return false;
            }

            pageId = existingPageId;
            slotId = insertedSlot;
            error.clear();
            return true;
        }

        // No existing page has enough space. Allocate a new one.
        uint32_t newPageId = pageAllocator.allocatePage();

        if (!slottedPageManager->createPage(newPageId, transactionId)) {
            error = "Could not initialize new typed data page";
            return false;
        }

        uint32_t insertedSlot = 0;

        if (!slottedPageManager->insertRecord(
                newPageId,
                payload,
                insertedSlot,
                transactionId)) {
            error = "Could not insert record into new typed page";
            return false;
        }

        // Register the page after its first record is persisted.
        if (!catalog.addPage(tableName, newPageId)) {
            error = "Could not register new typed data page";
            return false;
        }

        pageIds.push_back(newPageId);

        pageId = newPageId;
        slotId = insertedSlot;
        error.clear();
        return true;
    }

    // Reads a typed row using its persistent page and slot location.
    bool readRow(
        uint32_t pageId,
        uint32_t slotId,
        Row& row,
        string& error
    ) {
        row.clear();

        if (!typedStorage || slottedPageManager == nullptr) {
            error = "Typed reading requires a typed table";
            return false;
        }

        if (!ownsPage(pageId)) {
            error = "Page does not belong to this table";
            return false;
        }

        vector<uint8_t> payload;

        if (!slottedPageManager->readRecord(
                pageId,
                slotId,
                payload)) {
            error = "Record not found at the specified location";
            return false;
        }

        return decodeRecord(schema, payload, row, error);
    }

    // Deletes a typed row using its persistent page and slot location.
    bool deleteRow(
        uint32_t pageId,
        uint32_t slotId,
        string& error,
        uint64_t transactionId = 0
    ) {
        if (!typedStorage || slottedPageManager == nullptr) {
            error = "Typed deletion requires a typed table";
            return false;
        }

        if (!ownsPage(pageId)) {
            error = "Page does not belong to this table";
            return false;
        }

        if (!slottedPageManager->deleteRecord(
                pageId, slotId, transactionId)) {
            error = "Could not delete typed record";
            return false;
        }

        error.clear();
        return true;
    }

    // Returns the schema of this table.
    const TableSchema& getSchema() const {
        return schema;
    }

    // Reports whether this table uses typed storage.
    bool usesTypedStorage() const {
        return typedStorage;
    }
        
    // Prints all legacy records in ascending ID order.
    // The output stream defaults to cout for backward compatibility.
    void printAll(ostream& output = cout) const {
        if (typedStorage) {
            output << "Typed table: use readRow() to retrieve records\n";
            return;
        }

        vector<Record> records;
        Record record;

        // Collect all live records.
        for (const Page& currentPage : pages) {
            for (uint32_t i = 0;
                i < currentPage.getSlotCount(); i++) {

                if (currentPage.readRecord(i, record)) {
                    records.push_back(record);
                }
            }
        }

        // Sort records by their IDs.
        sort(
            records.begin(),
            records.end(),
            [](const Record& a, const Record& b) {
                return a.id < b.id;
            }
        );

        // Write records to the selected output stream.
        for (const Record& item : records) {
            output << item.id << " - " << item.name << '\n';
        }

        output << "Total records: " << records.size() << '\n';
    }


    // Searches for a legacy record by ID.
    bool findRecord(int id, Record& result) const {
        if (typedStorage) {
            return false;
        }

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

    // Finds the stable location of a legacy record.
    bool findRecordLocation(
        int id,
        uint32_t& pageId,
        uint32_t& slot
    ) const {
        if (typedStorage) {
            return false;
        }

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

    // Deletes a legacy record by ID.
    bool deleteRecord(int id) {
        if (typedStorage) {
            return false;
        }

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
                    if (!updatedPage.deleteRecord(i)) {
                        return false;
                    }

                    PageBuffer buffer = serializePage(updatedPage);
                    persistLegacyPage(pageIds[pageIndex], buffer);

                    pages[pageIndex] = updatedPage;
                    return true;
                }
            }
        }

        return false;
    }

    // Returns the number of pages owned by this table.
    size_t getPageCount() const {
        return pageIds.size();
    }

    // Returns the number of live records.
    size_t getRecordCount() const {
        size_t total = 0;

        if (!typedStorage) {
            for (const Page& currentPage : pages) {
                total += currentPage.getLiveRecordCount();
            }

            return total;
        }

        for (uint32_t pageId : pageIds) {
            SlottedPage page;

            if (slottedPageManager->readPage(pageId, page)) {
                total += page.getLiveRecordCount();
            }
        }

        return total;
    }
    // Scans every live record in the table and returns decoded rows.
    // This deliberately does not use the primary-key B+ tree.
    bool scanRows(vector<Row>& rows, string& error) {
        rows.clear();

        if (!typedStorage || slottedPageManager == nullptr) {
            error = "Full scan requires a typed table";
            return false;
        }

        for (uint32_t pageId : pageIds) {
            SlottedPage page;

            if (!slottedPageManager->readPage(pageId, page)) {
                error = "Could not read page during full scan";
                rows.clear();
                return false;
            }

            // Visit every slot, skipping deleted records.
            for (uint32_t slotId = 0;
                slotId < page.getSlotCount();
                slotId++) {

                vector<uint8_t> payload;

                if (!slottedPageManager->readRecord(
                        pageId, slotId, payload)) {
                    continue;
                }

                Row row;

                if (!decodeRecord(schema, payload, row, error)) {
                    rows.clear();
                    return false;
                }

                rows.push_back(row);
            }
        }

        error.clear();
        return true;
    }

    // Returns this table's name.
    string getName() const {
        return tableName;
    }
};
