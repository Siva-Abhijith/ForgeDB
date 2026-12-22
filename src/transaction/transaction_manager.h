#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

#include "transaction.h"
#include "storage/wal_manager.h"
#include "storage/page.h"

class BufferPoolManager;

class TransactionManager {
public:
    explicit TransactionManager(WalManager& walManager);

    std::shared_ptr<Transaction> beginTransaction();

    uint64_t updatePage(
        uint64_t transactionId,
        BufferPoolManager& bufferPool,
        uint32_t pageId,
        const PageBuffer& afterImage
    );

    void commitTransaction(uint64_t transactionId);
    void abortTransaction(uint64_t transactionId);

    std::shared_ptr<Transaction> getTransaction(
        uint64_t transactionId
    ) const;

    size_t getActiveTransactionCount() const;

private:
    WalManager& walManager;

    mutable std::mutex mutex;

    uint64_t nextTransactionId = 1;

    std::unordered_map<
        uint64_t,
        std::shared_ptr<Transaction>
    > activeTransactions;

    // Non-owning: the buffer pool must outlive every transaction that uses it.
    std::unordered_map<uint64_t, BufferPoolManager*> transactionBufferPools;

    // Maps each locked page to the transaction that currently owns its lock.
    std::unordered_map<uint32_t, uint64_t> pageLocks;

    void initializeNextTransactionId();

    // Release every page lock owned by the specified transaction.
    void releasePageLocks(uint64_t transactionId);
};