#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "table.h"
#include "record_location.h"
#include "index/b_plus_tree.h"

// Combines typed table storage with a persistent primary-key index.
class IndexedTable {
private:
    Table& table;
    Catalog& catalog;
    PageAllocator& allocator;
    BufferPoolManager& bufferPool;

    BPlusTree<int64_t, uint64_t> primaryIndex;

    uint32_t indexId;

public:
    // Opens the primary-key index or creates it when one does not exist.
    IndexedTable(
        Table& typedTable,
        Catalog& databaseCatalog,
        PageAllocator& pageAllocator,
        BufferPoolManager& pool,
        uint32_t tableIndexId
    )
        : table(typedTable),
          catalog(databaseCatalog),
          allocator(pageAllocator),
          bufferPool(pool),
          primaryIndex(
              allocator,
              bufferPool,
              tableIndexId,
              [&]() {
                  TableInfo info;

                  if (!catalog.getTable(table.getName(), info)) {
                      throw std::runtime_error(
                          "Could not find table metadata"
                      );
                  }

                  return info.indexMetadataPageId;
              }()
          ),
          indexId(tableIndexId) {

        // Store the metadata page ID when creating a new index.
        TableInfo info;

        if (!catalog.getTable(table.getName(), info)) {
            throw std::runtime_error("Table does not exist");
        }

        if (info.indexMetadataPageId == NO_INDEX_METADATA_PAGE) {
            if (!catalog.setIndexMetadataPage(
                    table.getName(),
                    primaryIndex.getMetadataPageId())) {
                throw std::runtime_error(
                    "Could not register primary-key index"
                );
            }
        }
    }

    // Inserts a row and indexes its primary-key value.
    bool insert(
        int64_t primaryKey,
        const Row& row,
        std::string& error
    ) {
        uint64_t existingLocation = 0;

        if (primaryIndex.search(primaryKey, existingLocation)) {
            error = "Duplicate primary key";
            return false;
        }

        uint32_t pageId = 0;
        uint32_t slotId = 0;

        if (!table.insertRow(row, pageId, slotId, error)) {
            return false;
        }

        uint64_t location = encodeRecordLocation(pageId, slotId);

        if (!primaryIndex.insert(primaryKey, location)) {
            // Roll back the row if index insertion fails.
            std::string deleteError;
            table.deleteRow(pageId, slotId, deleteError);

            error = "Could not insert primary-key index entry";
            return false;
        }

        error.clear();
        return true;
    }

    // Looks up a row directly through the primary-key index.
    bool search(
        int64_t primaryKey,
        Row& result,
        std::string& error
    ) {
        uint64_t location = 0;

        if (!primaryIndex.search(primaryKey, location)) {
            error = "Primary key not found";
            return false;
        }

        uint32_t pageId = decodeRecordPageId(location);
        uint32_t slotId = decodeRecordSlotId(location);

        if (!table.readRow(pageId, slotId, result, error)) {
            error = "Index points to an invalid record: " + error;
            return false;
        }

        error.clear();
        return true;
    }

    // Deletes the row and its corresponding index entry.
    bool erase(
        int64_t primaryKey,
        std::string& error
    ) {
        uint64_t location = 0;

        if (!primaryIndex.search(primaryKey, location)) {
            error = "Primary key not found";
            return false;
        }

        uint32_t pageId = decodeRecordPageId(location);
        uint32_t slotId = decodeRecordSlotId(location);

        if (!table.deleteRow(pageId, slotId, error)) {
            return false;
        }

        if (!primaryIndex.erase(primaryKey)) {
            error = "Could not remove primary-key index entry";
            return false;
        }

        error.clear();
        return true;
    }

    // Returns the persistent index metadata page ID.
    uint32_t getIndexMetadataPageId() const {
        return primaryIndex.getMetadataPageId();
    }

    // Flushes the index pages.
    void flush() {
        primaryIndex.flush();
    }
};