
#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/slotted_page_manager.h"
#include "storage/recovery_manager.h"
#include "storage/wal_manager.h"

// Fails immediately when a test condition is false.
void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int main() {
    const std::string databaseFile = "slotted_manager_test.db";

    std::remove(databaseFile.c_str());

    try {
        uint32_t firstSlot = 0;
        uint32_t secondSlot = 0;

        const std::vector<uint8_t> firstRecord = {
            'F', 'o', 'r', 'g', 'e'
        };

        const std::vector<uint8_t> secondRecord = {
            'D', 'a', 't', 'a', 'b', 'a', 's', 'e'
        };

        // First database session.
        {
            DiskManager disk(databaseFile);

            // Ensure page 0 physically exists before fetching it.
            PageBuffer initialPage{};
            disk.writePage(0, initialPage.data());

            BufferPoolManager pool(3, disk);
            SlottedPageManager manager(pool);

            check(manager.createPage(0),
                  "Could not create slotted page");

            check(manager.insertRecord(
                      0, firstRecord, firstSlot),
                  "Could not insert first record");

            check(manager.insertRecord(
                      0, secondRecord, secondSlot),
                  "Could not insert second record");

            check(firstSlot == 0 && secondSlot == 1,
                  "Unexpected slot IDs");

            // Flush dirty pages before closing this session.
            manager.flushAll();
        }

        std::cout << "[PASS] Page written and flushed\n";

        // Second database session simulates a restart.
        {
            DiskManager disk(databaseFile);
            BufferPoolManager pool(3, disk);
            SlottedPageManager manager(pool);

            std::vector<uint8_t> result;

            check(manager.readRecord(0, firstSlot, result),
                  "First record was lost after restart");

            check(result == firstRecord,
                  "First record changed after restart");

            check(manager.readRecord(0, secondSlot, result),
                  "Second record was lost after restart");

            check(result == secondRecord,
                  "Second record changed after restart");

            std::cout << "[PASS] Records recovered after restart\n";

            // Delete the first record and flush the change.
            check(manager.deleteRecord(0, firstSlot),
                  "Could not delete first record");

            manager.flushAll();
        }

        std::cout << "[PASS] Deletion persisted\n";

        // Third session verifies deletion and slot stability.
        {
            DiskManager disk(databaseFile);
            BufferPoolManager pool(3, disk);
            SlottedPageManager manager(pool);

            std::vector<uint8_t> result;

            check(!manager.readRecord(0, firstSlot, result),
                  "Deleted record reappeared");

            check(manager.readRecord(0, secondSlot, result),
                  "Remaining record was lost");

            check(result == secondRecord,
                  "Remaining record changed");

            std::cout << "[PASS] Deletion survived another restart\n";
            std::cout << "[PASS] Remaining slot stayed stable\n";
        }

        std::remove(databaseFile.c_str());

        // WAL-backed page creation and updates must survive a restart even
        // when dirty buffer-pool pages were never flushed to the data file.
        const std::string walDatabaseFile = "slotted_manager_wal_test.db";
        const std::string walFile = walDatabaseFile + ".wal";
        std::remove(walDatabaseFile.c_str());
        std::remove(walFile.c_str());

        uint32_t walPageId = 0;
        uint32_t walSlotId = 0;
        const std::vector<uint8_t> walRecord = {'W', 'A', 'L'};

        {
            DiskManager disk(walDatabaseFile);
            WalManager wal(walFile);
            BufferPoolManager pool(3, disk, &wal);
            TransactionManager transactions(wal);
            walPageId = disk.reservePage();
            SlottedPageManager manager(pool, &transactions);

            check(manager.createPage(walPageId),
                  "Could not WAL-initialize slotted page");
            check(manager.insertRecord(walPageId, walRecord, walSlotId),
                  "Could not WAL-insert slotted record");

            const auto records = wal.readAll();
            size_t committedUpdates = 0;
            for (const WalRecord& record : records) {
                if (record.type == WalRecordType::COMMIT) {
                    ++committedUpdates;
                }
            }
            check(committedUpdates >= 2,
                  "Page creation and insertion were not committed to WAL");
            // Intentionally do not flush the buffer pool. Recovery must redo
            // the committed page images from the WAL.
        }

        {
            DiskManager disk(walDatabaseFile);
            WalManager wal(walFile);
            RecoveryManager recovery(wal, disk);
            recovery.recover();

            BufferPoolManager pool(3, disk, &wal);
            SlottedPageManager manager(pool);
            std::vector<uint8_t> recovered;
            check(manager.readRecord(walPageId, walSlotId, recovered),
                  "Committed WAL record was not recovered");
            check(recovered == walRecord,
                  "Recovered WAL record contents changed");
        }

        std::remove(walDatabaseFile.c_str());
        std::remove(walFile.c_str());

        std::cout << "\nAll persistent slotted-page tests passed.\n";
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
