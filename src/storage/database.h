
#pragma once

#include <bits/stdc++.h>

#include "disk_manager.h"
#include "wal_manager.h"
#include "recovery_manager.h"
#include "buffer_pool_manager.h"
#include "slotted_page_manager.h"
#include "catalog.h"
#include "table.h"
#include "page_allocator.h"
#include "transaction/transaction_manager.h"

using namespace std;

class Database {
private:
    // Disk manager must be initialized first.
    DiskManager db;

    // One shared WAL instance for recovery and transactions.
    WalManager walManager;

    // Recovery runs before the buffer pool is constructed.
    static DiskManager& recoverBeforeBufferPool(
        DiskManager& disk,
        WalManager& wal
    ) {
        RecoveryManager recovery(wal, disk);
        recovery.recover();
        return disk;
    }

    // Shared page cache with WAL-before-data enforcement.
    BufferPoolManager bufferPool;

    // Uses the same WAL manager as the buffer pool and recovery.
    TransactionManager transactionManager;

    SlottedPageManager slottedPageManager;
    PageAllocator pageAllocator;
    Catalog catalog;

    void initializePage(uint32_t pageId) {
        Page emptyPage;
        PageBuffer image = serializePage(emptyPage);

        auto transaction = transactionManager.beginTransaction();
        try {
            transactionManager.updatePage(
                transaction->getTransactionId(),
                bufferPool,
                pageId,
                image
            );
            transactionManager.commitTransaction(
                transaction->getTransactionId()
            );
        } catch (...) {
            try {
                transactionManager.abortTransaction(
                    transaction->getTransactionId()
                );
            } catch (...) {
                // Leave the original failure intact. Startup recovery will
                // undo any transaction that could not be fully aborted.
            }
            throw;
        }
    }

public:
    explicit Database(
        const string& databaseFile = "database.fdb",
        const string& catalogFile = "catalog.fdb",
        size_t bufferPoolSize = 16
    )
        : db(databaseFile),
          walManager(databaseFile + ".wal"),
          bufferPool(
              bufferPoolSize,
              recoverBeforeBufferPool(db, walManager),
              &walManager
          ),
          transactionManager(walManager),
          slottedPageManager(bufferPool, &transactionManager),
          pageAllocator(db),
          catalog(catalogFile) {
    }

    bool createTable(const string& tableName) {
        if (catalog.tableExists(tableName)) {
            return false;
        }

        uint32_t pageId = pageAllocator.allocatePage();
        initializePage(pageId);

        return catalog.createTable(tableName, pageId);
    }

    unique_ptr<Table> openTable(const string& tableName) {
        if (!catalog.tableExists(tableName)) {
            throw runtime_error(
                "Table does not exist: " + tableName
            );
        }

        string counterFile = tableName + "_ids.txt";

        return make_unique<Table>(
            db,
            catalog,
            pageAllocator,
            slottedPageManager,
            tableName,
            counterFile,
            &transactionManager,
            &bufferPool
        );
    }

    bool createTable(
        const string& tableName,
        const TableSchema& schema
    ) {
        if (catalog.tableExists(tableName)) {
            return false;
        }

        string error;

        if (!schema.isValid(error)) {
            throw runtime_error("Invalid table schema: " + error);
        }

        uint32_t pageId = pageAllocator.allocatePage();

        if (!slottedPageManager.createPage(pageId)) {
            throw runtime_error(
                "Could not initialize typed table page"
            );
        }

        TableInfo info;
        info.name = tableName;
        info.pageIds.push_back(pageId);
        info.schema = schema;

        return catalog.createTable(info);
    }

    DiskManager& getDiskManager() {
        return db;
    }

    WalManager& getWalManager() {
        return walManager;
    }

    BufferPoolManager& getBufferPoolManager() {
        return bufferPool;
    }

    SlottedPageManager& getSlottedPageManager() {
        return slottedPageManager;
    }

    PageAllocator& getPageAllocator() {
        return pageAllocator;
    }

    Catalog& getCatalog() {
        return catalog;
    }

    TransactionManager& getTransactionManager() {
        return transactionManager;
    }

    void flushAll() {
        bufferPool.flushAll();
    }

    void listTables() const {
        catalog.listTables();
    }

    bool tableExists(const string& tableName) const {
        return catalog.tableExists(tableName);
    }

    size_t getTableCount() const {
        return catalog.getTableCount();
    }
};
