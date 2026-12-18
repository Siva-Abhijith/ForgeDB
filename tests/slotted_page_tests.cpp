
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/slotted_page.h"

// Fails immediately when a test condition is false.
void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

int main() {
    try {
        SlottedPage page;

        uint32_t slotA = 0;
        uint32_t slotB = 0;
        uint32_t slotC = 0;

        std::vector<uint8_t> recordA(100, 'A');
        std::vector<uint8_t> recordB(200, 'B');
        std::vector<uint8_t> recordC(300, 'C');

        // Insert three records of different sizes.
        check(page.insertRecord(recordA, slotA), "Insert A failed");
        check(page.insertRecord(recordB, slotB), "Insert B failed");
        check(page.insertRecord(recordC, slotC), "Insert C failed");

        check(slotA == 0 && slotB == 1 && slotC == 2,
              "Unexpected initial slot IDs");

        std::cout << "[PASS] Multiple variable-length records\n";

        // Record free space before deletion.
        uint32_t freeBeforeDelete = page.getFreeSpace();

        // Delete the middle record.
        check(page.deleteRecord(slotB), "Delete B failed");

        check(page.getFreeSpace() > freeBeforeDelete,
              "Deleting B did not reclaim space");

        check(page.getLiveRecordCount() == 2,
              "Live record count is incorrect");

        std::cout << "[PASS] Deleted payload space reclaimed\n";

        // Remaining records must retain their original slot IDs.
        std::vector<uint8_t> result;

        check(page.readRecord(slotA, result) && result == recordA,
              "Record A changed after compaction");

        check(page.readRecord(slotC, result) && result == recordC,
              "Record C changed after compaction");

        check(!page.readRecord(slotB, result),
              "Deleted record B is still readable");

        std::cout << "[PASS] Stable slot IDs after compaction\n";

        // Insert a new record into reclaimed space.
        std::vector<uint8_t> recordD(150, 'D');
        uint32_t slotD = 0;

        check(page.insertRecord(recordD, slotD),
              "Could not reuse reclaimed space");

        check(slotD == 3, "New record reused an old slot ID");

        check(page.readRecord(slotD, result) && result == recordD,
              "New record D could not be read");

        std::cout << "[PASS] Reclaimed space reused\n";

        // Serialize and restore the compacted page.
        SlottedPageBuffer buffer = page.serialize();
        SlottedPage restored;

        check(restored.deserialize(buffer),
              "Restoring compacted page failed");

        check(restored.readRecord(slotA, result) && result == recordA,
              "Record A changed after restoration");

        check(restored.readRecord(slotC, result) && result == recordC,
              "Record C changed after restoration");

        check(restored.readRecord(slotD, result) && result == recordD,
              "Record D changed after restoration");

        check(!restored.readRecord(slotB, result),
              "Deleted record B reappeared after restoration");

        std::cout << "[PASS] Compacted page persistence\n";

        // Test repeated deletion and compaction.
        check(restored.deleteRecord(slotA),
              "Second deletion failed");

        check(restored.deleteRecord(slotC),
              "Third deletion failed");

        check(restored.getLiveRecordCount() == 1,
              "Live count incorrect after repeated deletions");

        check(restored.readRecord(slotD, result) && result == recordD,
              "Remaining record changed after repeated deletions");

        std::cout << "[PASS] Repeated deletion and compaction\n";

        // The page must remain structurally valid.
        check(restored.isValid(),
              "Page became invalid after compaction");

        std::cout << "[PASS] Page validation\n";

        std::cout << "\nAll slotted page compaction tests passed.\n";
        return 0;
    }
    catch (const std::exception& error) {
        std::cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
