
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/buffer_pool_manager.h"
#include "storage/disk_manager.h"
#include "storage/wal_manager.h"
#include "transaction/transaction_manager.h"

namespace {

int passed = 0;
int failed = 0;

const std::string TEST_WAL = "transaction_manager_test.wal";
const std::string TEST_DB = "transaction_manager_test.db";

// Mock disk manager providing zero-filled pages for isolated tests.
class MockDiskManager : public DiskManager {
public:
    MockDiskManager()
        : DiskManager(TEST_DB) {
    }

    void readPage(uint32_t pageId, char* data) override {
        std::memset(data, 0, PAGE_SIZE);
    }

    void writePage(uint32_t pageId, const char* data) override {
        writeCount++;
        lastWrittenPageId = pageId;

        std::memcpy(
            lastWrittenPage.data(),
            data,
            PAGE_SIZE
        );
    }

    int writeCount = 0;
    uint32_t lastWrittenPageId = 0;
    PageBuffer lastWrittenPage{};
};

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void cleanup() {
    std::remove(TEST_WAL.c_str());
    std::remove(TEST_DB.c_str());
}

void runTest(const std::string& name, void (*test)()) {
    cleanup();

    try {
        test();
        passed++;
        std::cout << "[PASS] " << name << '\n';
    } catch (const std::exception& error) {
        failed++;
        std::cout << "[FAIL] " << name << ": "
                  << error.what() << '\n';
    }

    cleanup();
}

void testBeginTransaction() {
    WalManager wal(TEST_WAL);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    check(
        transaction->getTransactionId() == 1,
        "First transaction ID should be one"
    );

    check(
        transaction->getState() == TransactionState::ACTIVE,
        "New transaction should be active"
    );

    check(
        manager.getActiveTransactionCount() == 1,
        "Active transaction count should be one"
    );

    std::vector<WalRecord> records = wal.readAll();

    check(records.size() == 1, "Expected one WAL record");

    check(
        records[0].type == WalRecordType::BEGIN,
        "Expected BEGIN record"
    );

    check(
        records[0].transactionId == 1,
        "BEGIN transaction ID mismatch"
    );
}

void testCommitTransaction() {
    WalManager wal(TEST_WAL);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    manager.commitTransaction(transaction->getTransactionId());

    check(
        transaction->getState() == TransactionState::COMMITTED,
        "Transaction should be committed"
    );

    check(
        manager.getActiveTransactionCount() == 0,
        "Committed transaction should leave active map"
    );

    check(
        wal.getDurableLsn() == 2,
        "COMMIT record should be durable"
    );

    std::vector<WalRecord> records = wal.readAll();

    check(records.size() == 2, "Expected BEGIN and COMMIT records");

    check(
        records[1].type == WalRecordType::COMMIT,
        "Second record should be COMMIT"
    );

    check(
        records[1].previousLsn == records[0].lsn,
        "COMMIT previous LSN mismatch"
    );
}

void testAbortTransaction() {
    WalManager wal(TEST_WAL);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    manager.abortTransaction(transaction->getTransactionId());

    check(
        transaction->getState() == TransactionState::ABORTED,
        "Transaction should be aborted"
    );

    check(
        manager.getActiveTransactionCount() == 0,
        "Aborted transaction should leave active map"
    );

    check(
        wal.getDurableLsn() == 2,
        "ABORT record should be durable"
    );

    std::vector<WalRecord> records = wal.readAll();

    check(records.size() == 2, "Expected BEGIN and ABORT records");

    check(
        records[1].type == WalRecordType::ABORT,
        "Second record should be ABORT"
    );
}

void testMultipleTransactions() {
    WalManager wal(TEST_WAL);
    TransactionManager manager(wal);

    auto first = manager.beginTransaction();
    auto second = manager.beginTransaction();

    check(
        first->getTransactionId() != second->getTransactionId(),
        "Transaction IDs should be unique"
    );

    check(
        manager.getActiveTransactionCount() == 2,
        "Expected two active transactions"
    );

    manager.commitTransaction(first->getTransactionId());
    manager.abortTransaction(second->getTransactionId());

    check(
        manager.getActiveTransactionCount() == 0,
        "All completed transactions should be removed"
    );
}

void testInvalidTransactionRejected() {
    WalManager wal(TEST_WAL);
    TransactionManager manager(wal);

    bool commitRejected = false;
    bool abortRejected = false;

    try {
        manager.commitTransaction(999);
    } catch (const std::invalid_argument&) {
        commitRejected = true;
    }

    try {
        manager.abortTransaction(999);
    } catch (const std::invalid_argument&) {
        abortRejected = true;
    }

    check(commitRejected, "Invalid commit should be rejected");
    check(abortRejected, "Invalid abort should be rejected");
}

void testTransactionIdContinuesAfterReopen() {
    uint64_t firstId = 0;

    {
        WalManager wal(TEST_WAL);
        TransactionManager manager(wal);

        auto transaction = manager.beginTransaction();
        firstId = transaction->getTransactionId();

        manager.commitTransaction(firstId);
    }

    {
        WalManager wal(TEST_WAL);
        TransactionManager manager(wal);

        auto transaction = manager.beginTransaction();

        check(
            transaction->getTransactionId() > firstId,
            "Transaction ID was reused after reopening"
        );
    }
}

// Verify page images are logged and applied in the correct order.
void testPageUpdate() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    PageBuffer afterImage{};
    afterImage.fill('A');

    uint64_t updateLsn = manager.updatePage(
        transaction->getTransactionId(),
        bufferPool,
        0,
        afterImage
    );

    check(
        updateLsn == transaction->getLastLsn(),
        "Transaction last LSN was not updated"
    );

    std::vector<WalRecord> records = wal.readAll();

    check(
        records.size() == 2,
        "Expected BEGIN and UPDATE records"
    );

    check(
        records[1].type == WalRecordType::UPDATE,
        "Expected UPDATE record"
    );

    check(
        records[1].pageId == 0,
        "UPDATE page ID mismatch"
    );

    check(
        records[1].previousLsn == records[0].lsn,
        "UPDATE previous LSN mismatch"
    );

    WalPageUpdatePayload decoded;
    std::string error;

    check(
        deserializePageUpdatePayload(
            records[1].payload,
            decoded,
            &error
        ),
        "Could not decode page update payload: " + error
    );

    check(
        decoded.beforeImage[0] == 0,
        "Before-image should contain the original zero byte"
    );

    check(
        decoded.afterImage[0] == static_cast<uint8_t>('A'),
        "After-image was not stored correctly"
    );

    // Fetching an already cached page must return the updated image.
    PageBuffer* cachedPage = bufferPool.fetchPage(0);

    check(cachedPage != nullptr, "Updated page could not be fetched");

    check(
        *cachedPage == afterImage,
        "Cached page does not contain the after-image"
    );

    check(
        bufferPool.unpinPage(0),
        "Could not release the additional page pin"
    );

    // Flushing must make the WAL durable before writing the data page.
    check(
        bufferPool.flushPage(0),
        "Could not flush updated page"
    );

    check(
        wal.getDurableLsn() >= updateLsn,
        "WAL was not durable before the page write"
    );

    check(
        disk.writeCount == 1,
        "Expected exactly one data-page write"
    );

    check(
        disk.lastWrittenPage == afterImage,
        "Disk received an incorrect page image"
    );

}

// An inactive transaction must not load or modify a page.
void testPageUpdateRejectsInactiveTransaction() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    PageBuffer afterImage{};
    afterImage.fill('B');

    bool rejected = false;

    try {
        manager.updatePage(
            999,
            bufferPool,
            0,
            afterImage
        );
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    check(
        rejected,
        "Inactive transaction update was accepted"
    );

    check(
        bufferPool.getUsedFrameCount() == 0,
        "Invalid transaction unexpectedly loaded a page"
    );

    check(
        wal.readAll().empty(),
        "Invalid transaction unexpectedly wrote a WAL record"
    );
}

// Multiple updates must form one continuous transaction WAL chain.
void testMultiplePageUpdates() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    PageBuffer firstImage{};
    firstImage.fill('X');

    uint64_t firstLsn = manager.updatePage(
        transaction->getTransactionId(),
        bufferPool,
        0,
        firstImage
    );

    PageBuffer secondImage{};
    secondImage.fill('Y');

    uint64_t secondLsn = manager.updatePage(
        transaction->getTransactionId(),
        bufferPool,
        0,
        secondImage
    );

    check(
        secondLsn > firstLsn,
        "Second update LSN should be greater"
    );

    check(
        transaction->getLastLsn() == secondLsn,
        "Transaction last LSN should reference second update"
    );

    std::vector<WalRecord> records = wal.readAll();

    check(
        records.size() == 3,
        "Expected BEGIN and two UPDATE records"
    );

    check(
        records[2].previousLsn == records[1].lsn,
        "Second UPDATE does not link to first UPDATE"
    );

    PageBuffer* cachedPage = bufferPool.fetchPage(0);

    check(cachedPage != nullptr, "Updated page could not be fetched");

    check(
        *cachedPage == secondImage,
        "Second update did not replace the first image"
    );

    check(
        bufferPool.unpinPage(0), 
        "Could not release verification pin"
    );

    check(
        bufferPool.flushPage(0),
        "Could not flush multiply updated page"
    );
}

void testAbortRestoresPageAndWritesClr() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto transaction = manager.beginTransaction();

    // First update.
    PageBuffer firstImage{};
    firstImage.fill('A');

    manager.updatePage(
        transaction->getTransactionId(),
        bufferPool,
        0,
        firstImage
    );

    // Second update to the same page.
    PageBuffer secondImage{};
    secondImage.fill('B');

    manager.updatePage(
        transaction->getTransactionId(),
        bufferPool,
        0,
        secondImage
    );

    // Abort should undo both updates.
    manager.abortTransaction(transaction->getTransactionId());

    PageBuffer* restored = bufferPool.fetchPage(0);

    check(restored != nullptr, "Could not fetch page after abort");

    PageBuffer zeroImage{};

    check(
        *restored == zeroImage,
        "Abort did not restore the original page image"
    );

    check(
        bufferPool.unpinPage(0),
        "Could not unpin restored page"
    );

    const std::vector<WalRecord> records = wal.readAll();

    size_t clrCount = 0;
    bool sawAbort = false;

    for (const WalRecord& record : records) {
        if (record.type == WalRecordType::CLR) {
            ++clrCount;

            check(
                record.payload.size() == sizeof(uint64_t) + PAGE_SIZE,
                "CLR payload has an unexpected size"
            );
        }

        if (record.type == WalRecordType::ABORT) {
            sawAbort = true;

            check(
                record.lsn == wal.getDurableLsn(),
                "ABORT record should be durable"
            );
        }
    }

    check(clrCount == 2, "Expected one CLR for each UPDATE");
    check(sawAbort, "Expected a durable ABORT record");

    check(
        transaction->getState() == TransactionState::ABORTED,
        "Transaction state should be ABORTED"
    );
}
// A second transaction must not update a page locked by another transaction.
void testPageLockRejectsSecondTransaction() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto first = manager.beginTransaction();
    auto second = manager.beginTransaction();

    PageBuffer firstImage{};
    firstImage.fill('A');

    manager.updatePage(
        first->getTransactionId(),
        bufferPool,
        0,
        firstImage
    );

    PageBuffer secondImage{};
    secondImage.fill('B');

    bool rejected = false;

    try {
        manager.updatePage(
            second->getTransactionId(),
            bufferPool,
            0,
            secondImage
        );
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    check(
        rejected,
        "Second transaction updated a page locked by the first"
    );

    // Finish both transactions.
    manager.commitTransaction(first->getTransactionId());
    manager.abortTransaction(second->getTransactionId());
}

// Committing a transaction must release its page locks.
void testCommitReleasesPageLock() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto first = manager.beginTransaction();
    auto second = manager.beginTransaction();

    PageBuffer firstImage{};
    firstImage.fill('A');

    manager.updatePage(
        first->getTransactionId(),
        bufferPool,
        0,
        firstImage
    );

    manager.commitTransaction(first->getTransactionId());

    PageBuffer secondImage{};
    secondImage.fill('B');

    bool updateSucceeded = true;

    try {
        manager.updatePage(
            second->getTransactionId(),
            bufferPool,
            0,
            secondImage
        );
    } catch (...) {
        updateSucceeded = false;
    }

    check(
        updateSucceeded,
        "Page lock was not released after commit"
    );

    manager.commitTransaction(second->getTransactionId());
}

// Aborting a transaction must release its page locks.
void testAbortReleasesPageLock() {
    WalManager wal(TEST_WAL);
    MockDiskManager disk;
    BufferPoolManager bufferPool(2, disk, &wal);
    TransactionManager manager(wal);

    auto first = manager.beginTransaction();
    auto second = manager.beginTransaction();

    PageBuffer firstImage{};
    firstImage.fill('A');

    manager.updatePage(
        first->getTransactionId(),
        bufferPool,
        0,
        firstImage
    );

    manager.abortTransaction(first->getTransactionId());

    PageBuffer secondImage{};
    secondImage.fill('B');

    bool updateSucceeded = true;

    try {
        manager.updatePage(
            second->getTransactionId(),
            bufferPool,
            0,
            secondImage
        );
    } catch (...) {
        updateSucceeded = false;
    }

    check(
        updateSucceeded,
        "Page lock was not released after abort"
    );

    manager.commitTransaction(second->getTransactionId());
}

} // namespace

int main() {
    runTest("Begin transaction", testBeginTransaction);
    runTest("Commit transaction", testCommitTransaction);
    runTest("Abort transaction", testAbortTransaction);
    runTest("Multiple transactions", testMultipleTransactions);
    runTest("Invalid transaction rejected", testInvalidTransactionRejected);
    runTest(
        "Transaction ID continues after reopen",
        testTransactionIdContinuesAfterReopen
    );

    runTest("Page update", testPageUpdate);
    runTest(
        "Page update rejects inactive transaction",
        testPageUpdateRejectsInactiveTransaction
    );
    runTest("Multiple page updates", testMultiplePageUpdates);
    runTest(
        "Abort restores page and writes CLRs",
        testAbortRestoresPageAndWritesClr
    );
    runTest(
        "Page lock rejects second transaction",
        testPageLockRejectsSecondTransaction
    );
    
    runTest(
        "Commit releases page lock",
        testCommitReleasesPageLock
    );
    
    runTest(
        "Abort releases page lock",
        testAbortReleasesPageLock
    );
    std::cout << "\n-----------------------------\n";
    std::cout << "Passed: " << passed << '\n';
    std::cout << "Failed: " << failed << '\n';
    std::cout << "-----------------------------\n";

    return failed == 0 ? 0 : 1;
}
