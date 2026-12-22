#include <array>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/disk_manager.h"
#include "storage/recovery_manager.h"
#include "storage/wal_record.h"
#include "storage/wal_manager.h"

namespace {

int passed = 0;
int failed = 0;

const std::string TEST_DB = "recovery_manager_test.db";
const std::string TEST_WAL = "recovery_manager_test.wal";

using TestPage = std::array<uint8_t, WAL_PAGE_IMAGE_SIZE>;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void cleanup() {
    std::remove(TEST_DB.c_str());
    std::remove(TEST_WAL.c_str());
}

void runTest(const std::string& name, void (*test)()) {
    cleanup();

    try {
        test();
        ++passed;
        std::cout << "[PASS] " << name << '\n';
    } catch (const std::exception& error) {
        ++failed;
        std::cout << "[FAIL] " << name << ": "
                  << error.what() << '\n';
    }

    cleanup();
}

TestPage makePage(uint8_t value) {
    TestPage page{};
    page.fill(value);
    return page;
}

void writePage(DiskManager& disk, const TestPage& page) {
    disk.writePage(
        0,
        reinterpret_cast<const char*>(page.data())
    );
}

TestPage readPage(DiskManager& disk) {
    TestPage page{};

    disk.readPage(
        0,
        reinterpret_cast<char*>(page.data())
    );

    return page;
}

WalRecord makeRecord(
    WalRecordType type,
    uint64_t transactionId,
    uint32_t pageId = WAL_NO_PAGE_ID,
    uint64_t previousLsn = 0
) {
    WalRecord record;
    record.type = type;
    record.transactionId = transactionId;
    record.pageId = pageId;
    record.previousLsn = previousLsn;
    return record;
}

uint64_t appendUpdate(
    WalManager& wal,
    uint64_t transactionId,
    uint64_t previousLsn,
    const TestPage& before,
    const TestPage& after
) {
    WalPageUpdatePayload payload;
    payload.beforeImage = before;
    payload.afterImage = after;

    WalRecord update = makeRecord(
        WalRecordType::UPDATE,
        transactionId,
        0,
        previousLsn
    );

    update.payload = serializePageUpdatePayload(payload);

    return wal.appendAndFlush(update);
}

std::vector<uint8_t> makeClrPayload(
    uint64_t originalLsn,
    const TestPage& before
) {
    std::vector<uint8_t> payload(
        sizeof(uint64_t) + WAL_PAGE_IMAGE_SIZE
    );

    for (size_t i = 0; i < sizeof(uint64_t); ++i) {
        payload[i] = static_cast<uint8_t>(
            (originalLsn >> (i * 8)) & 0xFF
        );
    }

    std::memcpy(
        payload.data() + sizeof(uint64_t),
        before.data(),
        before.size()
    );

    return payload;
}

void testCommittedTransactionIsRedone() {
    const TestPage before = makePage(0x11);
    const TestPage after = makePage(0x22);

    DiskManager disk(TEST_DB);
    writePage(disk, before);

    WalManager wal(TEST_WAL);

    const uint64_t beginLsn = wal.appendAndFlush(
        makeRecord(WalRecordType::BEGIN, 1)
    );

    const uint64_t updateLsn = appendUpdate(
        wal,
        1,
        beginLsn,
        before,
        after
    );

    wal.appendAndFlush(
        makeRecord(
            WalRecordType::COMMIT,
            1,
            WAL_NO_PAGE_ID,
            updateLsn
        )
    );

    // Simulate a crash before the updated page reaches disk.
    writePage(disk, before);

    RecoveryManager recovery(wal, disk);
    recovery.recover();

    check(
        readPage(disk) == after,
        "Committed transaction's page image was not redone"
    );
}

void testIncompleteTransactionIsUndone() {
    const TestPage before = makePage(0x33);
    const TestPage after = makePage(0x44);

    DiskManager disk(TEST_DB);
    writePage(disk, before);

    WalManager wal(TEST_WAL);

    const uint64_t beginLsn = wal.appendAndFlush(
        makeRecord(WalRecordType::BEGIN, 2)
    );

    const uint64_t updateLsn = appendUpdate(
        wal,
        2,
        beginLsn,
        before,
        after
    );

    // Simulate the uncommitted page having reached disk before a crash.
    writePage(disk, after);

    RecoveryManager recovery(wal, disk);
    recovery.recover();

    check(
        readPage(disk) == before,
        "Incomplete transaction was not rolled back"
    );

    const std::vector<WalRecord> records = wal.readAll();

    bool foundClr = false;
    bool foundAbort = false;

    for (const WalRecord& record : records) {
        if (record.transactionId != 2) {
            continue;
        }

        if (record.type == WalRecordType::CLR) {
            foundClr = true;
        }

        if (record.type == WalRecordType::ABORT) {
            foundAbort = true;
        }
    }

    check(foundClr, "Recovery did not write a CLR");
    check(foundAbort, "Recovery did not write an ABORT record");

    check(
        updateLsn < records.back().lsn,
        "Recovery records should follow the original UPDATE"
    );
}

void testInterruptedRollbackCanResume() {
    const TestPage before = makePage(0x55);
    const TestPage after = makePage(0x66);

    DiskManager disk(TEST_DB);
    writePage(disk, after);

    WalManager wal(TEST_WAL);

    const uint64_t beginLsn = wal.appendAndFlush(
        makeRecord(WalRecordType::BEGIN, 3)
    );

    const uint64_t updateLsn = appendUpdate(
        wal,
        3,
        beginLsn,
        before,
        after
    );

    // Simulate recovery having written and flushed a CLR,
    // but crashing before applying its page image.
    WalRecord clr = makeRecord(
        WalRecordType::CLR,
        3,
        0,
        updateLsn
    );

    clr.payload = makeClrPayload(updateLsn, before);
    wal.appendAndFlush(clr);

    RecoveryManager recovery(wal, disk);
    recovery.recover();

    check(
        readPage(disk) == before,
        "Recovery did not replay the existing CLR"
    );

    std::vector<WalRecord> records = wal.readAll();

    bool foundAbort = false;

    for (const WalRecord& record : records) {
        if (record.transactionId == 3 &&
            record.type == WalRecordType::ABORT) {
            foundAbort = true;
        }
    }

    check(
        foundAbort,
        "Recovery did not finish the interrupted rollback"
    );

    // A second recovery must not change the result.
    recovery.recover();

    check(
        readPage(disk) == before,
        "Repeated recovery changed the restored page"
    );

    records = wal.readAll();

    size_t abortCount = 0;

    for (const WalRecord& record : records) {
        if (record.transactionId == 3 &&
            record.type == WalRecordType::ABORT) {
            ++abortCount;
        }
    }

    check(
        abortCount == 1,
        "Repeated recovery wrote a duplicate ABORT record"
    );
}

void testInterleavedIncompleteTransactionsAreUndone() {
    const TestPage original = makePage(0x10);
    const TestPage firstUpdate = makePage(0x20);
    const TestPage secondUpdate = makePage(0x30);
    const TestPage thirdUpdate = makePage(0x40);

    DiskManager disk(TEST_DB);
    writePage(disk, original);

    WalManager wal(TEST_WAL);

    const uint64_t begin1 = wal.appendAndFlush(
        makeRecord(WalRecordType::BEGIN, 4)
    );

    const uint64_t update1 = appendUpdate(
        wal, 4, begin1, original, firstUpdate
    );

    const uint64_t begin2 = wal.appendAndFlush(
        makeRecord(WalRecordType::BEGIN, 5)
    );

    const uint64_t update2 = appendUpdate(
        wal, 5, begin2, firstUpdate, secondUpdate
    );

    const uint64_t update3 = appendUpdate(
        wal, 4, update1, secondUpdate, thirdUpdate
    );

    check(
        begin1 < update1 &&
        update1 < begin2 &&
        begin2 < update2 &&
        update2 < update3,
        "Test WAL records are not interleaved as expected"
    );

    // Simulate all uncommitted updates reaching disk.
    writePage(disk, thirdUpdate);

    RecoveryManager recovery(wal, disk);
    recovery.recover();

    check(
        readPage(disk) == original,
        "Interleaved incomplete transactions did not restore the original page"
    );

    const std::vector<WalRecord> records = wal.readAll();

    size_t clrCount = 0;
    size_t abortCount = 0;

    for (const WalRecord& record : records) {
        if (record.type == WalRecordType::CLR) {
            ++clrCount;
        }

        if (record.type == WalRecordType::ABORT) {
            ++abortCount;
        }
    }

    check(clrCount == 3, "Recovery did not compensate all three updates");
    check(abortCount == 2, "Recovery did not abort both transactions");
}

} // namespace

int main() {
    runTest(
        "Committed transaction is redone",
        testCommittedTransactionIsRedone
    );

    runTest(
        "Incomplete transaction is undone",
        testIncompleteTransactionIsUndone
    );

    runTest(
        "Interrupted rollback can resume",
        testInterruptedRollbackCanResume
    );
    
    runTest(
        "Interleaved incomplete transactions are undone",
        testInterleavedIncompleteTransactionsAreUndone
    );

    std::cout << "\nPassed: " << passed
              << "\nFailed: " << failed << '\n';

    return failed == 0 ? 0 : 1;
}