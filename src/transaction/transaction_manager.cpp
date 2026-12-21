
#include "transaction_manager.h"

#include "storage/buffer_pool_manager.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <vector>

namespace {

// Automatically releases the page pin when updatePage() exits.
class PagePinGuard {
public:
    PagePinGuard(BufferPoolManager& manager, uint32_t pageId)
        : manager(manager), pageId(pageId) {
    }

    ~PagePinGuard() {
        if (active) {
            manager.unpinPage(pageId);
        }
    }

    PagePinGuard(const PagePinGuard&) = delete;
    PagePinGuard& operator=(const PagePinGuard&) = delete;

private:
    BufferPoolManager& manager;
    uint32_t pageId;
    bool active = true;
};

} // namespace

TransactionManager::TransactionManager(WalManager& walManager)
    : walManager(walManager) {
    initializeNextTransactionId();
}

// Avoid reusing transaction IDs after reopening an existing WAL.
void TransactionManager::initializeNextTransactionId() {
    std::vector<WalRecord> records = walManager.readAll();

    uint64_t highestTransactionId = 0;

    for (const WalRecord& record : records) {
        highestTransactionId = std::max(
            highestTransactionId,
            record.transactionId
        );
    }

    if (highestTransactionId ==
        std::numeric_limits<uint64_t>::max()) {
        throw std::overflow_error(
            "Transaction ID space exhausted"
        );
    }

    nextTransactionId = highestTransactionId + 1;
}

std::shared_ptr<Transaction>
TransactionManager::beginTransaction() {
    std::lock_guard<std::mutex> lock(mutex);

    if (nextTransactionId ==
        std::numeric_limits<uint64_t>::max()) {
        throw std::overflow_error(
            "Transaction ID space exhausted"
        );
    }

    uint64_t transactionId = nextTransactionId;

    auto transaction = std::make_shared<Transaction>(
        transactionId
    );

    WalRecord record;
    record.type = WalRecordType::BEGIN;
    record.transactionId = transactionId;
    record.previousLsn = 0;

    uint64_t lsn = walManager.append(record);

    transaction->setLastLsn(lsn);

    activeTransactions.emplace(
        transactionId,
        transaction
    );

    nextTransactionId++;

    return transaction;
}

// Log the before-image and after-image before changing the cached page.
uint64_t TransactionManager::updatePage(
    uint64_t transactionId,
    BufferPoolManager& bufferPool,
    uint32_t pageId,
    const PageBuffer& afterImage
) {
    std::lock_guard<std::mutex> lock(mutex);

    auto iterator = activeTransactions.find(transactionId);

    if (iterator == activeTransactions.end()) {
        throw std::invalid_argument(
            "Transaction is not active"
        );
    }

    std::shared_ptr<Transaction> transaction = iterator->second;

    if (transaction->getState() != TransactionState::ACTIVE) {
        throw std::logic_error(
            "Cannot update a page using an inactive transaction"
        );
    }

    // Fetch and pin the page before reading its current contents.
    PageBuffer* currentPage = bufferPool.fetchPage(pageId);

    if (currentPage == nullptr) {
        throw std::runtime_error(
            "Could not fetch page: buffer pool has no available frame"
        );
    }

    PagePinGuard pinGuard(bufferPool, pageId);

    WalPageUpdatePayload payload;

    // Capture the before-image.
    for (size_t i = 0; i < PAGE_SIZE; i++) {
        payload.beforeImage[i] =
            static_cast<uint8_t>(
                static_cast<unsigned char>((*currentPage)[i])
            );
    }

    // Capture the after-image.
    for (size_t i = 0; i < PAGE_SIZE; i++) {
        payload.afterImage[i] =
            static_cast<uint8_t>(
                static_cast<unsigned char>(afterImage[i])
            );
    }

    // Build the transaction's UPDATE log record.
    WalRecord record;
    record.type = WalRecordType::UPDATE;
    record.transactionId = transactionId;
    record.pageId = pageId;
    record.previousLsn = transaction->getLastLsn();
    record.payload = serializePageUpdatePayload(payload);

    // Append WAL before modifying the cached page.
    uint64_t lsn = walManager.append(record);

    transaction->setLastLsn(lsn);

    if (!bufferPool.applyPageUpdate(pageId, afterImage, lsn)) {
        throw std::runtime_error(
            "WAL UPDATE was appended, but the page image could not be applied"
        );
    }

    return lsn;
}

void TransactionManager::commitTransaction(
    uint64_t transactionId
) {
    std::lock_guard<std::mutex> lock(mutex);

    auto iterator = activeTransactions.find(transactionId);

    if (iterator == activeTransactions.end()) {
        throw std::invalid_argument(
            "Transaction is not active"
        );
    }

    std::shared_ptr<Transaction> transaction = iterator->second;

    WalRecord record;
    record.type = WalRecordType::COMMIT;
    record.transactionId = transactionId;
    record.previousLsn = transaction->getLastLsn();

    // Persist the COMMIT record before changing transaction state.
    uint64_t lsn = walManager.appendAndFlush(record);

    transaction->setLastLsn(lsn);
    transaction->commit();

    activeTransactions.erase(iterator);
}

void TransactionManager::abortTransaction(
    uint64_t transactionId
) {
    std::lock_guard<std::mutex> lock(mutex);

    auto iterator = activeTransactions.find(transactionId);

    if (iterator == activeTransactions.end()) {
        throw std::invalid_argument(
            "Transaction is not active"
        );
    }

    std::shared_ptr<Transaction> transaction = iterator->second;

    WalRecord record;
    record.type = WalRecordType::ABORT;
    record.transactionId = transactionId;
    record.previousLsn = transaction->getLastLsn();

    // Persist ABORT before changing transaction state.
    uint64_t lsn = walManager.appendAndFlush(record);

    transaction->setLastLsn(lsn);
    transaction->abort();

    activeTransactions.erase(iterator);
}

std::shared_ptr<Transaction>
TransactionManager::getTransaction(uint64_t transactionId) const {
    std::lock_guard<std::mutex> lock(mutex);

    auto iterator = activeTransactions.find(transactionId);

    if (iterator == activeTransactions.end()) {
        return nullptr;
    }

    return iterator->second;
}

size_t TransactionManager::getActiveTransactionCount() const {
    std::lock_guard<std::mutex> lock(mutex);
    return activeTransactions.size();
}
