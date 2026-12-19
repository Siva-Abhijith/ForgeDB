#include <bits/stdc++.h>
#include "index/b_plus_tree.h"
#include "storage/record_location.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

// Test B+ tree behavior under ascending and descending insertion orders.
void testOrderedInsertions(bool ascending) {
    const string testFile = ascending
        ? "b_plus_tree_ascending_test.db"
        : "b_plus_tree_descending_test.db";

    const int TOTAL_KEYS = 5000;
    const uint32_t METADATA_PAGE_ID = 1;

    remove(testFile.c_str());

    try {
        uint32_t metadataPageId = INVALID_PAGE_ID;

        // Create a fresh tree with a small buffer pool.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                METADATA_PAGE_ID
            );

            metadataPageId = tree.getMetadataPageId();

            // Insert keys in the selected order.
            for (int i = 0; i < TOTAL_KEYS; i++) {
                int64_t key = ascending
                    ? i + 1
                    : TOTAL_KEYS - i;

                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Ordered insertion failed"
                );
            }

            // Verify every inserted key.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Ordered insertion key could not be found"
                );

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Ordered insertion returned incorrect value"
                );
            }

            tree.flush();
        }

        // Reopen the tree and verify persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                METADATA_PAGE_ID,
                metadataPageId
            );

            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Ordered key missing after restart"
                );

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Ordered key value changed after restart"
                );
            }

            tree.flush();
        }

        cout << "[PASS] "
             << (ascending ? "Ascending" : "Descending")
             << " insertion of " << TOTAL_KEYS
             << " keys and restart recovery\n";

        remove(testFile.c_str());
    }
    catch (...) {
        remove(testFile.c_str());
        throw;
    }
}


// Stress-test random deletion while checking all surviving keys.

 // Stress-test random deletion and verify persistence after restart.
void testRandomDeletions() {
    const string testFile = "b_plus_tree_random_delete_test.db";
    const int TOTAL_KEYS = 10000;

    // Keep the deletion order available across restart scopes.
    vector<int64_t> keys(TOTAL_KEYS);
    iota(keys.begin(), keys.end(), 1);

    mt19937 generator(12345);
    shuffle(keys.begin(), keys.end(), generator);

    uint32_t metadataPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());

    try {
        // Create the tree and perform random deletions.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1
            );

            metadataPageId = tree.getMetadataPageId();

            // Insert all keys.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Initial insertion failed during deletion test"
                );
            }

            // Delete half the keys in random order.
            for (int i = 0; i < TOTAL_KEYS / 2; i++) {
                check(
                    tree.erase(keys[i]),
                    "Random deletion failed"
                );
            }

            // Verify every key before restart.
            uint64_t result = 0;

            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                bool wasDeleted = find(
                    keys.begin(),
                    keys.begin() + TOTAL_KEYS / 2,
                    key
                ) != keys.begin() + TOTAL_KEYS / 2;

                bool found = tree.search(key, result);

                check(
                    found != wasDeleted,
                    "Random deletion produced incorrect search state"
                );

                if (found) {
                    check(
                        result == static_cast<uint64_t>(key * 10),
                        "Surviving key returned incorrect value"
                    );
                }
            }

            tree.flush();
        }

        cout << "[PASS] 5,000 random deletions and survivor verification\n";

        // Reopen the same tree and verify deletion persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            uint64_t result = 0;

            // Verify all deleted and surviving keys after restart.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                bool wasDeleted = find(
                    keys.begin(),
                    keys.begin() + TOTAL_KEYS / 2,
                    key
                ) != keys.begin() + TOTAL_KEYS / 2;

                bool found = tree.search(key, result);

                check(
                    found != wasDeleted,
                    "Random deletion state changed after restart"
                );

                if (found) {
                    check(
                        result == static_cast<uint64_t>(key * 10),
                        "Surviving key value changed after restart"
                    );
                }
            }

            tree.flush();
        }

        cout << "[PASS] Random deletion persistence after restart\n";

        remove(testFile.c_str());
    }
    catch (...) {
        remove(testFile.c_str());
        throw;
    }
}


int main() {
    const string testFile = "persistent_b_plus_tree_test.db";

    const int TOTAL_KEYS = 10000;

    const int64_t MIN_KEY = numeric_limits<int64_t>::min();
    const int64_t MAX_KEY = numeric_limits<int64_t>::max();

    const int64_t LARGE_NEGATIVE_KEY = -8123456789LL;
    const int64_t LARGE_POSITIVE_KEY = 8123456789LL;

    uint32_t metadataPageId = INVALID_PAGE_ID;

    try {
        // Test packed page/slot locations across the full 32-bit ranges.
        const uint32_t testPageId = 0xFEDCBA98U;
        const uint32_t testSlotId = 0x87654321U;
        const uint64_t packedLocation =
            encodeRecordLocation(testPageId, testSlotId);

        check(
            decodeRecordPageId(packedLocation) == testPageId,
            "Packed record page ID did not round-trip"
        );

        check(
            decodeRecordSlotId(packedLocation) == testSlotId,
            "Packed record slot ID did not round-trip"
        );

        check(
            packedLocation > static_cast<uint64_t>(
                numeric_limits<uint32_t>::max()
            ),
            "Packed record location did not retain 64-bit range"
        );

        cout << "[PASS] 64-bit record-location packing and unpacking\n";

        remove(testFile.c_str());

        // Test 1: Insert keys using a very small buffer pool.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);

            // Three frames force frequent page eviction.
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1
            );

            metadataPageId = tree.getMetadataPageId();

            // Insert extreme and large 64-bit keys.
            check(
                tree.insert(MIN_KEY, packedLocation),
                "Could not insert minimum 64-bit key"
            );

            check(
                tree.insert(LARGE_NEGATIVE_KEY, 7002),
                "Could not insert large negative key"
            );

            check(
                tree.insert(LARGE_POSITIVE_KEY, 7003),
                "Could not insert large positive key"
            );

            check(
                tree.insert(MAX_KEY, 7004),
                "Could not insert maximum 64-bit key"
            );

            cout << "[PASS] Extreme 64-bit key insertions\n";

            // Generate ordinary keys from 1 to 10,000.
            vector<int64_t> keys(TOTAL_KEYS);

            iota(keys.begin(), keys.end(), 1);

            // Shuffle keys using a fixed seed.
            mt19937 generator(42);
            shuffle(keys.begin(), keys.end(), generator);

            // Insert ordinary keys in random order.
            for (int64_t key : keys) {
                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Random insertion failed"
                );
            }

            cout << "[PASS] 10,000 random insertions with three frames\n";

            // Test 2: Search for every ordinary key.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Could not find inserted key"
                );

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Incorrect value returned"
                );
            }

            cout << "[PASS] Searching all 10,000 ordinary keys\n";

            // Test 3: Search for extreme keys.
            uint64_t result = 0;

            check(
                tree.search(MIN_KEY, result) && result == packedLocation,
                "Minimum 64-bit key lookup failed"
            );

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                result == 7002,
                "Large negative key lookup failed"
            );

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                result == 7003,
                "Large positive key lookup failed"
            );

            check(
                tree.search(MAX_KEY, result) && result == 7004,
                "Maximum 64-bit key lookup failed"
            );

            cout << "[PASS] Extreme 64-bit key searches\n";

            // Test 4: Reject missing keys.
            check(
                !tree.search(0, result),
                "Found missing key 0"
            );

            check(
                !tree.search(10001, result),
                "Found missing key 10001"
            );

            cout << "[PASS] Missing-key searches\n";

            // Test 5: Reject duplicate keys.
            check(
                !tree.insert(5000, 12345),
                "Duplicate key was accepted"
            );

            check(
                !tree.insert(MIN_KEY, 12345),
                "Duplicate minimum key was accepted"
            );

            check(
                !tree.insert(MAX_KEY, 12345),
                "Duplicate maximum key was accepted"
            );

            cout << "[PASS] Duplicate key rejection\n";

            // Test 6: Verify sorted traversal through linked leaves.
            ostringstream capturedOutput;
            streambuf* originalOutput = cout.rdbuf();

            cout.rdbuf(capturedOutput.rdbuf());

            tree.printAll();

            cout.rdbuf(originalOutput);

            istringstream output(capturedOutput.str());

            int64_t previousKey = MIN_KEY;
            int64_t currentKey;
            int printedCount = 0;

            bool firstKey = true;

            while (output >> currentKey) {
                if (!firstKey) {
                    check(
                        currentKey > previousKey,
                        "Leaf traversal is not sorted"
                    );
                }

                previousKey = currentKey;
                firstKey = false;
                printedCount++;
            }

            check(
                printedCount == TOTAL_KEYS + 4,
                "Incorrect number of keys in leaf traversal"
            );

            check(
                previousKey == MAX_KEY,
                "Incorrect final key in leaf traversal"
            );

            cout << "[PASS] Sorted traversal including extreme keys\n";

            // Persist all remaining dirty pages.
            tree.flush();
        }

        // Test 7: Reopen the database and recover all keys.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            // Recover all ordinary keys.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Could not recover key after reopening"
                );

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Recovered value is incorrect"
                );
            }

            // Recover the extreme keys.
            uint64_t result = 0;

            check(
                tree.search(MIN_KEY, result) && result == packedLocation,
                "Could not recover minimum key"
            );

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                result == 7002,
                "Could not recover large negative key"
            );

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                result == 7003,
                "Could not recover large positive key"
            );

            check(
                tree.search(MAX_KEY, result) && result == 7004,
                "Could not recover maximum key"
            );

            cout << "[PASS] Recovery of all keys after reopening\n";

            // Duplicates must remain rejected after reopening.
            check(
                !tree.insert(5000, 99999),
                "Duplicate key accepted after reopening"
            );

            // Insert another key after recovery.
            check(
                tree.insert(10001, 100010),
                "Insertion after reopening failed"
            );

            check(
                tree.search(10001, result) && result == 100010,
                "Could not find key inserted after reopening"
            );

            cout << "[PASS] Insertions after reopening\n";

            // Test 8: Delete existing keys.
            check(
                tree.erase(5000),
                "Could not delete an existing key"
            );

            check(
                !tree.search(5000, result),
                "Deleted key is still searchable"
            );

            // Deleting an already deleted key must return false.
            check(
                !tree.erase(5000),
                "Deleting an already deleted key should return false"
            );

            // Delete keys at different positions in the key range.
            check(
                tree.erase(1),
                "Could not delete the first ordinary key"
            );

            check(
                tree.erase(10001),
                "Could not delete the latest inserted key"
            );

            // Delete extreme 64-bit keys.
            check(
                tree.erase(MIN_KEY),
                "Could not delete minimum 64-bit key"
            );

            check(
                tree.erase(MAX_KEY),
                "Could not delete maximum 64-bit key"
            );

            // Verify deleted keys are no longer searchable.
            check(
                !tree.search(5000, result),
                "Deleted key 5000 is still searchable"
            );

            check(
                !tree.search(1, result),
                "Deleted key 1 is still searchable"
            );

            check(
                !tree.search(10001, result),
                "Deleted key 10001 is still searchable"
            );

            check(
                !tree.search(MIN_KEY, result),
                "Deleted minimum key is still searchable"
            );

            check(
                !tree.search(MAX_KEY, result),
                "Deleted maximum key is still searchable"
            );

            // Verify neighboring keys remain searchable.
            check(
                tree.search(2, result) && result == 20,
                "Neighboring key 2 was damaged by deletion"
            );

            check(
                tree.search(5001, result) && result == 50010,
                "Neighboring key 5001 was damaged by deletion"
            );

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                result == 7002,
                "Large negative key was damaged by deletion"
            );

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                result == 7003,
                "Large positive key was damaged by deletion"
            );

            cout << "[PASS] Lazy deletion and neighboring-key searches\n";

            // Persist the deletions.
            tree.flush();
        }

        // Test 9: Reopen again and verify insertion and deletion persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            uint64_t result = 0;

            // Verify deleted keys remain absent after reopening.
            check(
                !tree.search(5000, result),
                "Deleted key 5000 returned after reopening"
            );

            check(
                !tree.search(1, result),
                "Deleted key 1 returned after reopening"
            );

            check(
                !tree.search(10001, result),
                "Deleted key 10001 returned after reopening"
            );

            check(
                !tree.search(MIN_KEY, result),
                "Deleted minimum key returned after reopening"
            );

            check(
                !tree.search(MAX_KEY, result),
                "Deleted maximum key returned after reopening"
            );

            // Verify keys that were not deleted still exist.
            check(
                tree.search(2, result) && result == 20,
                "Neighboring key 2 was lost after reopening"
            );

            check(
                tree.search(5001, result) && result == 50010,
                "Neighboring key 5001 was lost after reopening"
            );

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                result == 7002,
                "Large negative key was lost after reopening"
            );

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                result == 7003,
                "Large positive key was lost after reopening"
            );

            // The newly inserted key was deleted before this restart.
            check(
                !tree.search(10001, result),
                "Deleted latest insertion returned after reopening"
            );

            cout << "[PASS] Deletions survive database reopening\n";
            cout << "[PASS] Remaining keys survive database reopening\n";

            tree.flush();
        }
        // Test insertion orders that can expose different split patterns.
        testOrderedInsertions(true);
        testOrderedInsertions(false);
        
        // Test random deletion and surviving-key integrity.    
        testRandomDeletions();

        remove(testFile.c_str());

        cout << "\nAll persistent B+ tree tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';

        remove(testFile.c_str());

        return 1;
    }
}