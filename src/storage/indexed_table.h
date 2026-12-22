#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "table.h"
#include "record_location.h"
#include "index/b_plus_tree.h"

// Combines typed table storage and its primary-key index.
class IndexedTable {
private:
    Table& table;
    Catalog& catalog;
    PageAllocator& allocator;
    BufferPoolManager& bufferPool;
    TransactionManager* transactionManager;

    std::unique_ptr<BPlusTree<int64_t, uint64_t>> primaryIndex;
    uint32_t indexId;

    void abortIfActive(uint64_t transactionId) noexcept {
        if (transactionManager == nullptr || transactionId == 0) {
            return;
        }

        try {
            transactionManager->abortTransaction(transactionId);
        } catch (...) {
            // Preserve the original operation error. Restart recovery will
            // finish undoing a transaction whose abort could not complete.
        }
    }

public:
    // Opens the primary-key index, optionally enabling shared row/index WAL
    // transactions. The transaction manager must use the same buffer pool WAL.
    IndexedTable(
        Table& typedTable,
        Catalog& databaseCatalog,
        PageAllocator& pageAllocator,
        BufferPoolManager& pool,
        uint32_t tableIndexId,
        TransactionManager* transactions = nullptr
    )
        : table(typedTable),
          catalog(databaseCatalog),
          allocator(pageAllocator),
          bufferPool(pool),
          transactionManager(transactions),
          primaryIndex([&]() {
              TableInfo info;
              if (!catalog.getTable(table.getName(), info)) {
                  throw std::runtime_error("Could not find table metadata");
              }
              if (transactions == nullptr) {
                  return std::make_unique<BPlusTree<int64_t, uint64_t>>(
                      allocator, pool, tableIndexId, info.indexMetadataPageId
                  );
              }
              return std::make_unique<BPlusTree<int64_t, uint64_t>>(
                  allocator, pool, *transactions,
                  tableIndexId, info.indexMetadataPageId
              );
          }()),
          indexId(tableIndexId) {

        TableInfo info;
        if (!catalog.getTable(table.getName(), info)) {
            throw std::runtime_error("Table does not exist");
        }

        if (info.indexMetadataPageId == NO_INDEX_METADATA_PAGE) {
            if (!catalog.setIndexMetadataPage(
                    table.getName(),
                    primaryIndex->getMetadataPageId())) {
                throw std::runtime_error(
                    "Could not register primary-key index"
                );
            }
        }
    }

    bool insert(
        int64_t primaryKey,
        const Row& row,
        std::string& error
    ) {
        uint64_t existingLocation = 0;
        if (primaryIndex->search(primaryKey, existingLocation)) {
            error = "Duplicate primary key";
            return false;
        }

        if (transactionManager == nullptr) {
            uint32_t pageId = 0;
            uint32_t slotId = 0;
            if (!table.insertRow(row, pageId, slotId, error)) {
                return false;
            }

            const uint64_t location = encodeRecordLocation(pageId, slotId);
            if (!primaryIndex->insert(primaryKey, location)) {
                std::string deleteError;
                table.deleteRow(pageId, slotId, deleteError);
                error = "Could not insert primary-key index entry";
                return false;
            }

            error.clear();
            return true;
        }

        auto transaction = transactionManager->beginTransaction();
        const uint64_t transactionId = transaction->getTransactionId();

        try {
            uint32_t pageId = 0;
            uint32_t slotId = 0;
            if (!table.insertRow(
                    row, pageId, slotId, error, transactionId)) {
                abortIfActive(transactionId);
                return false;
            }

            const uint64_t location = encodeRecordLocation(pageId, slotId);
            if (!primaryIndex->insertInTransaction(
                    primaryKey, location, transactionId)) {
                throw std::runtime_error(
                    "Could not insert primary-key index entry"
                );
            }

            transactionManager->commitTransaction(transactionId);
            error.clear();
            return true;
        } catch (const std::exception& exception) {
            abortIfActive(transactionId);
            error = exception.what();
            return false;
        } catch (...) {
            abortIfActive(transactionId);
            error = "Unknown failure during indexed insertion";
            return false;
        }
    }

    bool search(
        int64_t primaryKey,
        Row& result,
        std::string& error
    ) {
        uint64_t location = 0;
        if (!primaryIndex->search(primaryKey, location)) {
            error = "Primary key not found";
            return false;
        }

        const uint32_t pageId = decodeRecordPageId(location);
        const uint32_t slotId = decodeRecordSlotId(location);
        if (!table.readRow(pageId, slotId, result, error)) {
            error = "Index points to an invalid record: " + error;
            return false;
        }

        error.clear();
        return true;
    }

    bool erase(int64_t primaryKey, std::string& error) {
        uint64_t location = 0;
        if (!primaryIndex->search(primaryKey, location)) {
            error = "Primary key not found";
            return false;
        }

        const uint32_t pageId = decodeRecordPageId(location);
        const uint32_t slotId = decodeRecordSlotId(location);

        if (transactionManager == nullptr) {
            if (!table.deleteRow(pageId, slotId, error)) {
                return false;
            }
            if (!primaryIndex->erase(primaryKey)) {
                error = "Could not remove primary-key index entry";
                return false;
            }
            error.clear();
            return true;
        }

        auto transaction = transactionManager->beginTransaction();
        const uint64_t transactionId = transaction->getTransactionId();

        try {
            if (!table.deleteRow(
                    pageId, slotId, error, transactionId)) {
                abortIfActive(transactionId);
                return false;
            }

            if (!primaryIndex->eraseInTransaction(
                    primaryKey, transactionId)) {
                throw std::runtime_error(
                    "Could not remove primary-key index entry"
                );
            }

            transactionManager->commitTransaction(transactionId);
            error.clear();
            return true;
        } catch (const std::exception& exception) {
            abortIfActive(transactionId);
            error = exception.what();
            return false;
        } catch (...) {
            abortIfActive(transactionId);
            error = "Unknown failure during indexed deletion";
            return false;
        }
    }

    uint32_t getIndexMetadataPageId() const {
        return primaryIndex->getMetadataPageId();
    }

    void flush() {
        primaryIndex->flush();
    }
};
