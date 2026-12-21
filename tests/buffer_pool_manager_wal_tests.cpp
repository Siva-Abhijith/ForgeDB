
#include <cassert>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/buffer_pool_manager.h"
#include "storage/wal_manager.h"

// Mock disk manager that records page writes.
class MockDiskManager : public DiskManager {
public:
    explicit MockDiskManager(std::vector<std::string>& events)
        : DiskManager("buffer_pool_wal_test.db"),
          events(events) {
    }

    void readPage(uint32_t pageId, char* data) override {
        std::memset(data, 0, PAGE_SIZE);
    }

    void writePage(uint32_t pageId, const char* data) override {
        events.push_back("disk_write_" + std::to_string(pageId));
        writeCount++;
    }

    std::vector<std::string>& events;
    int writeCount = 0;
};

// Mock WAL manager that records LSN-aware flushes.
class MockWalManager : public WalManager {
public:
    explicit MockWalManager(std::vector<std::string>& events)
        : WalManager("buffer_pool_wal_test.wal"),
          events(events) {
    }

    void flushThrough(uint64_t lsn) override {
        events.push_back("wal_flush");
        lastFlushedLsn = lsn;
        flushCount++;

        if (shouldFail) {
            throw std::runtime_error(
                "Simulated WAL flush failure"
            );
        }
    }

    std::vector<std::string>& events;
    int flushCount = 0;
    uint64_t lastFlushedLsn = 0;
    bool shouldFail = false;
};

// Remove temporary test files.
void cleanupFiles() {
    std::remove("buffer_pool_wal_test.db");
    std::remove("buffer_pool_wal_test.wal");
}

// Test that WAL is flushed before a dirty page is written.
void testWalFlushBeforePageWrite() {
    cleanupFiles();

    std::vector<std::string> events;

    MockDiskManager disk(events);
    MockWalManager wal(events);

    BufferPoolManager bufferPool(2, disk, &wal);

    PageBuffer* page = bufferPool.fetchPage(0);
    assert(page != nullptr);

    assert(bufferPool.markDirty(0));
    assert(bufferPool.setPageLsn(0, 10));
    assert(bufferPool.unpinPage(0));

    assert(bufferPool.flushPage(0));

    assert(events.size() == 2);
    assert(events[0] == "wal_flush");
    assert(events[1] == "disk_write_0");

    assert(wal.flushCount == 1);
    assert(wal.lastFlushedLsn == 10);
    assert(disk.writeCount == 1);

    cleanupFiles();

    std::cout << "[PASS] WAL flush before page write\n";
}

// Test that a page without a WAL LSN does not trigger a WAL flush.
void testPageWithoutLsnDoesNotFlushWal() {
    cleanupFiles();

    std::vector<std::string> events;

    MockDiskManager disk(events);
    MockWalManager wal(events);

    BufferPoolManager bufferPool(2, disk, &wal);

    PageBuffer* page = bufferPool.fetchPage(0);
    assert(page != nullptr);

    assert(bufferPool.markDirty(0));
    assert(bufferPool.unpinPage(0));

    assert(bufferPool.flushPage(0));

    assert(wal.flushCount == 0);
    assert(disk.writeCount == 1);

    assert(events.size() == 1);
    assert(events[0] == "disk_write_0");

    cleanupFiles();

    std::cout << "[PASS] Page without LSN skips WAL flush\n";
}

// Test that FIFO eviction obeys WAL-before-data ordering.
void testFifoEvictionFlushesWalFirst() {
    cleanupFiles();

    std::vector<std::string> events;

    MockDiskManager disk(events);
    MockWalManager wal(events);

    BufferPoolManager bufferPool(1, disk, &wal);

    PageBuffer* firstPage = bufferPool.fetchPage(0);
    assert(firstPage != nullptr);

    assert(bufferPool.markDirty(0));
    assert(bufferPool.setPageLsn(0, 20));
    assert(bufferPool.unpinPage(0));

    // Fetching page 1 forces page 0 to be evicted.
    PageBuffer* secondPage = bufferPool.fetchPage(1);
    assert(secondPage != nullptr);

    assert(events.size() == 2);
    assert(events[0] == "wal_flush");
    assert(events[1] == "disk_write_0");

    assert(wal.flushCount == 1);
    assert(wal.lastFlushedLsn == 20);
    assert(disk.writeCount == 1);

    cleanupFiles();

    std::cout << "[PASS] FIFO eviction flushes WAL first\n";
}

// Test that a WAL failure prevents the database page write.
void testWalFailurePreventsPageWrite() {
    cleanupFiles();

    std::vector<std::string> events;

    MockDiskManager disk(events);
    MockWalManager wal(events);

    BufferPoolManager bufferPool(2, disk, &wal);

    PageBuffer* page = bufferPool.fetchPage(0);
    assert(page != nullptr);

    assert(bufferPool.markDirty(0));
    assert(bufferPool.setPageLsn(0, 30));
    assert(bufferPool.unpinPage(0));

    wal.shouldFail = true;

    bool exceptionThrown = false;

    try {
        bufferPool.flushPage(0);
    } catch (const std::runtime_error&) {
        exceptionThrown = true;
    }

    assert(exceptionThrown);
    assert(wal.flushCount == 1);
    assert(disk.writeCount == 0);

    assert(events.size() == 1);
    assert(events[0] == "wal_flush");

    // The dirty page should remain cached and retryable.
    wal.shouldFail = false;

    assert(bufferPool.flushPage(0));

    assert(wal.flushCount == 2);
    assert(disk.writeCount == 1);

    cleanupFiles();

    std::cout << "[PASS] WAL failure prevents page write\n";
}

int main() {
    testWalFlushBeforePageWrite();
    testPageWithoutLsnDoesNotFlushWal();
    testFifoEvictionFlushesWalFirst();
    testWalFailurePreventsPageWrite();

    std::cout << "\nAll WAL ordering tests passed.\n";

    return 0;
}
