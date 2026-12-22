#include "transaction_manager.h"

#include "storage/buffer_pool_manager.h"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <vector>
#include <array>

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

// CLR payload: original UPDATE LSN (little-endian uint64) followed by
// the page image that must be restored. Keeping the original LSN makes
// undo idempotent when an abort is retried after an interrupted attempt.
constexpr size_t CLR_ORIGINAL_LSN_SIZE = sizeof(uint64_t);
constexpr size_t CLR_PAYLOAD_SIZE = CLR_ORIGINAL_LSN_SIZE + PAGE_SIZE;

std::vector<uint8_t> makeClrPayload(
    uint64_t originalLsn,
    const std::array<uint8_t, PAGE_SIZE>& pageImage
) {
    std::vector<uint8_t> payload(CLR_PAYLOAD_SIZE);

    for (size_t i = 0; i < CLR_ORIGINAL_LSN_SIZE; ++i) {
        payload[i] = static_cast<uint8_t>(
            (originalLsn >> (i * 8)) & 0xFF
        );
    }

    std::copy(
        pageImage.begin(),
        pageImage.end(),
        payload.begin() + CLR_ORIGINAL_LSN_SIZE
    );

    return payload;
}

bool parseClrPayload(
    const std::vector<uint8_t>& payload,
    uint64_t& originalLsn,
    std::array<uint8_t, PAGE_SIZE>& pageImage
) {
    if (payload.size() != CLR_PAYLOAD_SIZE) {
        return false;
    }

    originalLsn = 0;

    for (size_t i = 0; i < CLR_ORIGINAL_LSN_SIZE; ++i) {
        originalLsn |= static_cast<uint64_t>(payload[i]) << (i * 8);
    }

    std::copy(
        payload.begin() + CLR_ORIGINAL_LSN_SIZE,
        payload.end(),
        pageImage.begin()
    );

    return originalLsn != 0;
}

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
void TransactionManager::releasePageLocks(uint64_t transactionId) {
    for (auto it = pageLocks.begin(); it != pageLocks.end();) {
        if (it->second == transactionId) {
            it = pageLocks.erase(it);
        } else {
            ++it;
        }
    }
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

    auto poolIt = transactionBufferPools.find(transactionId);

    if (poolIt != transactionBufferPools.end() &&
        poolIt->second != &bufferPool) {
        throw std::logic_error(
            "A transaction cannot update pages through multiple buffer pools"
        );
    }

    // Check whether another transaction already owns this page.
    auto lockIt = pageLocks.find(pageId);

    if (lockIt != pageLocks.end() &&
        lockIt->second != transactionId) {
        throw std::runtime_error(
            "Page is locked by another active transaction"
        );
    }

    // Acquire the page lock if this transaction does not already own it.
    bool acquiredNewLock = (lockIt == pageLocks.end());

    if (acquiredNewLock) {
        pageLocks.emplace(pageId, transactionId);
    }

    // Fetch and pin the page before reading its current contents.
    PageBuffer* currentPage = bufferPool.fetchPage(pageId);

    if (currentPage == nullptr) {
        if (acquiredNewLock) {
            pageLocks.erase(pageId);
        }

        throw std::runtime_error(
            "Could not fetch page: buffer pool has no available frame"
        );
    }

    PagePinGuard pinGuard(bufferPool, pageId);

    transactionBufferPools[transactionId] = &bufferPool;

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
    transactionBufferPools.erase(transactionId);
    releasePageLocks(transactionId);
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

    std::vector<WalRecord> records = walManager.readAll();

    BufferPoolManager* bufferPool = nullptr;

    auto poolIt = transactionBufferPools.find(transactionId);

    if (poolIt != transactionBufferPools.end()) {
        bufferPool = poolIt->second;
    }

    // Redo durable CLRs first. This handles a previous abort attempt that
    // stopped after writing a CLR but before applying its page image.
    std::unordered_map<uint64_t, bool> compensatedUpdates;

    for (const WalRecord& logRecord : records) {
        if (logRecord.transactionId != transactionId ||
            logRecord.type != WalRecordType::CLR) {
            continue;
        }

        uint64_t originalLsn = 0;
        std::array<uint8_t, PAGE_SIZE> image{};

        if (!parseClrPayload(
                logRecord.payload,
                originalLsn,
                image)) {
            throw std::runtime_error(
                "Malformed CLR payload in transaction WAL"
            );
        }

        compensatedUpdates[originalLsn] = true;

        if (bufferPool == nullptr) {
            throw std::logic_error(
                "Cannot finish rollback: transaction buffer pool is unavailable"
            );
        }

        PageBuffer restored{};

        for (size_t i = 0; i < PAGE_SIZE; ++i) {
            restored[i] = static_cast<char>(image[i]);
        }

        PageBuffer* page = bufferPool->fetchPage(logRecord.pageId);

        if (page == nullptr) {
            throw std::runtime_error(
                "Could not fetch page while replaying CLR"
            );
        }

        PagePinGuard pinGuard(*bufferPool, logRecord.pageId);

        if (!bufferPool->applyPageUpdate(
                logRecord.pageId,
                restored,
                logRecord.lsn)) {
            // The CLR may already be reflected in a cached page with a newer LSN.
            // applyPageUpdate intentionally rejects equal/older LSNs.
        }
    }

    // Undo UPDATEs newest-first. Each CLR is flushed before its page image is
    // applied, preserving WAL-before-data and making an interrupted undo redoable.
    for (auto logIt = records.rbegin(); logIt != records.rend(); ++logIt) {
        const WalRecord& update = *logIt;

        if (update.transactionId != transactionId ||
            update.type != WalRecordType::UPDATE ||
            compensatedUpdates.count(update.lsn) != 0) {
            continue;
        }

        WalPageUpdatePayload updatePayload;
        std::string decodeError;

        if (!deserializePageUpdatePayload(
                update.payload,
                updatePayload,
                &decodeError)) {
            throw std::runtime_error(
                "Cannot abort transaction: invalid UPDATE payload: " +
                decodeError
            );
        }

        if (bufferPool == nullptr) {
            throw std::logic_error(
                "Cannot rollback page updates: transaction buffer pool is unavailable"
            );
        }

        WalRecord clr;
        clr.type = WalRecordType::CLR;
        clr.transactionId = transactionId;
        clr.pageId = update.pageId;
        clr.previousLsn = transaction->getLastLsn();
        clr.payload = makeClrPayload(
            update.lsn,
            updatePayload.beforeImage
        );

        uint64_t clrLsn = walManager.appendAndFlush(clr);

        transaction->setLastLsn(clrLsn);

        PageBuffer restored{};

        for (size_t i = 0; i < PAGE_SIZE; ++i) {
            restored[i] = static_cast<char>(
                updatePayload.beforeImage[i]
            );
        }

        PageBuffer* page = bufferPool->fetchPage(update.pageId);

        if (page == nullptr) {
            throw std::runtime_error(
                "Could not fetch page while applying rollback"
            );
        }

        PagePinGuard pinGuard(*bufferPool, update.pageId);

        if (!bufferPool->applyPageUpdate(
                update.pageId,
                restored,
                clrLsn)) {
            throw std::runtime_error(
                "Could not apply rollback page image"
            );
        }

        compensatedUpdates[update.lsn] = true;
    }

    WalRecord abortRecord;
    abortRecord.type = WalRecordType::ABORT;
    abortRecord.transactionId = transactionId;
    abortRecord.previousLsn = transaction->getLastLsn();

    uint64_t abortLsn = walManager.appendAndFlush(abortRecord);

    transaction->setLastLsn(abortLsn);
    transaction->abort();

    activeTransactions.erase(iterator);
    transactionBufferPools.erase(transactionId);
    releasePageLocks(transactionId);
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