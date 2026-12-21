
#include <cstdio>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include <sys/stat.h>
#include <unistd.h>

#include "storage/wal_manager.h"

namespace {

int passed = 0;
int failed = 0;

const std::string TEST_WAL = "wal_manager_test.wal";

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void cleanup() {
    std::remove(TEST_WAL.c_str());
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

WalRecord makeRecord(
    WalRecordType type,
    uint64_t transactionId,
    uint32_t pageId = WAL_NO_PAGE_ID
) {
    WalRecord record;
    record.type = type;
    record.transactionId = transactionId;
    record.pageId = pageId;
    return record;
}

void testCreateEmptyWal() {
    WalManager wal(TEST_WAL);

    check(wal.getNextLsn() == 1, "First LSN should be one");
    check(wal.getFileSize() == 0, "New WAL should be empty");
    check(wal.readAll().empty(), "New WAL should contain no records");
}

void testAppendRecord() {
    WalManager wal(TEST_WAL);

    uint64_t lsn = wal.append(
        makeRecord(WalRecordType::BEGIN, 10)
    );

    check(lsn == 1, "First assigned LSN should be one");
    check(wal.getNextLsn() == 2, "Next LSN should be two");
    check(wal.getFileSize() > 0, "WAL file should not be empty");
}

void testSequentialLsnAssignment() {
    WalManager wal(TEST_WAL);

    uint64_t first = wal.append(
        makeRecord(WalRecordType::BEGIN, 10)
    );

    uint64_t second = wal.append(
        makeRecord(WalRecordType::UPDATE, 10, 5)
    );

    uint64_t third = wal.append(
        makeRecord(WalRecordType::COMMIT, 10)
    );

    check(first == 1, "First LSN incorrect");
    check(second == 2, "Second LSN incorrect");
    check(third == 3, "Third LSN incorrect");
}

void testReadAppendedRecords() {
    WalManager wal(TEST_WAL);

    wal.append(makeRecord(WalRecordType::BEGIN, 20));
    wal.append(makeRecord(WalRecordType::UPDATE, 20, 7));
    wal.append(makeRecord(WalRecordType::COMMIT, 20));

    std::vector<WalRecord> records = wal.readAll();

    check(records.size() == 3, "Expected three WAL records");

    check(
        records[0].type == WalRecordType::BEGIN,
        "First record should be BEGIN"
    );

    check(
        records[1].type == WalRecordType::UPDATE,
        "Second record should be UPDATE"
    );

    check(records[1].pageId == 7, "UPDATE page ID mismatch");

    check(
        records[2].type == WalRecordType::COMMIT,
        "Third record should be COMMIT"
    );
}

void testAppendAndFlush() {
    WalManager wal(TEST_WAL);

    uint64_t lsn = wal.appendAndFlush(
        makeRecord(WalRecordType::COMMIT, 30)
    );

    check(lsn == 1, "Unexpected assigned LSN");

    check(
        wal.readAll().size() == 1,
        "Flushed record should be readable"
    );

    check(
        wal.getDurableLsn() == 1,
        "Durable LSN should advance to one"
    );
}

void testReopenPreservesRecords() {
    uint64_t originalSize = 0;

    {
        WalManager wal(TEST_WAL);

        wal.append(makeRecord(WalRecordType::BEGIN, 40));
        wal.append(makeRecord(WalRecordType::COMMIT, 40));

        wal.flush();

        originalSize = wal.getFileSize();
    }

    {
        WalManager wal(TEST_WAL);

        check(
            wal.getNextLsn() == 3,
            "Next LSN should continue after reopening"
        );

        check(
            wal.getFileSize() == originalSize,
            "WAL file size changed after reopening"
        );

        check(
            wal.readAll().size() == 2,
            "Reopened WAL should contain two records"
        );
    }
}

void testAppendAfterReopen() {
    {
        WalManager wal(TEST_WAL);

        wal.append(makeRecord(WalRecordType::BEGIN, 50));
        wal.flush();
    }

    {
        WalManager wal(TEST_WAL);

        uint64_t lsn = wal.append(
            makeRecord(WalRecordType::COMMIT, 50)
        );

        check(lsn == 2, "LSN did not continue after reopening");

        check(
            wal.readAll().size() == 2,
            "Expected two records after reopening and appending"
        );
    }
}

void testIncompleteTailRecovery() {
    {
        WalManager wal(TEST_WAL);

        wal.append(makeRecord(WalRecordType::BEGIN, 60));
        wal.flush();
    }

    struct stat fileInfo {};

    check(
        stat(TEST_WAL.c_str(), &fileInfo) == 0,
        "Could not inspect WAL file"
    );

    uint64_t validSize = static_cast<uint64_t>(fileInfo.st_size);

    // Append bytes representing an interrupted final record header.
    {
        std::ofstream file(
            TEST_WAL,
            std::ios::binary | std::ios::app
        );

        check(file.good(), "Could not append incomplete tail");

        const char incomplete[] = {'F', 'W', 'A', 'L', 1, 0};

        file.write(incomplete, sizeof(incomplete));
    }

    {
        WalManager wal(TEST_WAL);

        check(
            wal.getFileSize() == validSize,
            "Incomplete tail was not removed"
        );

        check(
            wal.readAll().size() == 1,
            "Valid record was lost during tail recovery"
        );

        check(
            wal.getNextLsn() == 2,
            "Next LSN incorrect after tail recovery"
        );
    }
}

void testCompleteCorruptedRecordRejected() {
    {
        WalManager wal(TEST_WAL);

        wal.append(makeRecord(WalRecordType::BEGIN, 70));
        wal.flush();
    }

    // Corrupt a byte in the existing complete record.
    {
        std::fstream file(
            TEST_WAL,
            std::ios::binary | std::ios::in | std::ios::out
        );

        check(file.good(), "Could not open WAL for corruption test");

        file.seekp(20);
        char corrupted = 'X';
        file.write(&corrupted, 1);
    }

    bool rejected = false;

    try {
        WalManager wal(TEST_WAL);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    check(
        rejected,
        "Complete corrupted WAL record was accepted"
    );
}

void testFlushEmptyWal() {
    WalManager wal(TEST_WAL);

    wal.flush();

    check(
        wal.getFileSize() == 0,
        "Flushing an empty WAL should not add records"
    );

    check(
        wal.getDurableLsn() == 0,
        "Empty WAL should have durable LSN zero"
    );
}

// Verify that flushThrough advances the durable LSN.
void testFlushThroughAdvancesDurableLsn() {
    WalManager wal(TEST_WAL);

    wal.append(makeRecord(WalRecordType::BEGIN, 80));
    wal.append(makeRecord(WalRecordType::UPDATE, 80, 3));
    wal.append(makeRecord(WalRecordType::COMMIT, 80));

    check(
        wal.getDurableLsn() == 0,
        "Newly appended records should not be marked durable"
    );

    wal.flushThrough(2);

    // fsync synchronizes the complete file, so all three records
    // are durable even though the requested LSN was two.
    check(
        wal.getDurableLsn() == 3,
        "Durable LSN should reflect all synchronized records"
    );
}

// Verify that requesting an already durable LSN is harmless.
void testRepeatedFlushThrough() {
    WalManager wal(TEST_WAL);

    wal.append(makeRecord(WalRecordType::BEGIN, 90));
    wal.flushThrough(1);

    uint64_t durableBefore = wal.getDurableLsn();

    wal.flushThrough(1);

    check(
        wal.getDurableLsn() == durableBefore,
        "Repeated flush changed the durable LSN"
    );

    check(
        wal.getDurableLsn() == 1,
        "First record should remain durable"
    );
}

// Verify that future LSN requests are rejected.
void testFlushThroughRejectsUnknownLsn() {
    WalManager wal(TEST_WAL);

    wal.append(makeRecord(WalRecordType::BEGIN, 100));

    bool rejected = false;

    try {
        wal.flushThrough(2);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    check(
        rejected,
        "Flush request for an unappended LSN was accepted"
    );

    check(
        wal.getDurableLsn() == 0,
        "Invalid flush request changed durable LSN"
    );
}

// Verify that reopening does not make an unsafe durability claim.
void testReopenResetsDurableLsn() {
    {
        WalManager wal(TEST_WAL);

        wal.append(makeRecord(WalRecordType::BEGIN, 110));
        wal.append(makeRecord(WalRecordType::COMMIT, 110));

        wal.flush();

        check(
            wal.getDurableLsn() == 2,
            "Both records should be durable before reopening"
        );
    }

    {
        WalManager wal(TEST_WAL);

        check(
            wal.getNextLsn() == 3,
            "LSN sequence should survive reopening"
        );

        check(
            wal.getDurableLsn() == 0,
            "Reopened WAL should conservatively reset durable LSN"
        );

        wal.flushThrough(1);

        check(
            wal.getDurableLsn() == 2,
            "Flush after reopening should restore durability state"
        );
    }
}

} // namespace

int main() {
    runTest("Create empty WAL", testCreateEmptyWal);
    runTest("Append record", testAppendRecord);
    runTest("Sequential LSN assignment", testSequentialLsnAssignment);
    runTest("Read appended records", testReadAppendedRecords);
    runTest("Append and flush", testAppendAndFlush);
    runTest("Reopen preserves records", testReopenPreservesRecords);
    runTest("Append after reopen", testAppendAfterReopen);
    runTest("Incomplete tail recovery", testIncompleteTailRecovery);
    runTest(
        "Complete corrupted record rejection",
        testCompleteCorruptedRecordRejected
    );
    runTest("Flush empty WAL", testFlushEmptyWal);

    runTest(
        "Flush through advances durable LSN",
        testFlushThroughAdvancesDurableLsn
    );

    runTest(
        "Repeated flush through",
        testRepeatedFlushThrough
    );

    runTest(
        "Flush through rejects unknown LSN",
        testFlushThroughRejectsUnknownLsn
    );

    runTest(
        "Reopen resets durable LSN",
        testReopenResetsDurableLsn
    );

    std::cout << "\n-----------------------------\n";
    std::cout << "Passed: " << passed << '\n';
    std::cout << "Failed: " << failed << '\n';
    std::cout << "-----------------------------\n";

    return failed == 0 ? 0 : 1;
}
