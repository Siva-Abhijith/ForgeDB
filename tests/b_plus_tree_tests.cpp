
#include <bits/stdc++.h>
#include "index/b_plus_tree.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string testFile = "persistent_b_plus_tree_test.db";

    try {
        remove(testFile.c_str());

        const int TOTAL_KEYS = 10000;
        uint32_t metadataPageId = INVALID_PAGE_ID;

        // Test 1: Insert 10,000 keys in random order.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(16, disk);

            BPlusTree<int64_t, int32_t> tree(
                allocator,
                pool,
                1
            );

            metadataPageId = tree.getMetadataPageId();

            vector<int64_t> keys(TOTAL_KEYS);
            iota(keys.begin(), keys.end(), 1);

            mt19937 generator(42);
            shuffle(keys.begin(), keys.end(), generator);

            for (int64_t key : keys) {
                check(
                    tree.insert(key, static_cast<int32_t>(key * 10)),
                    "Random insertion failed"
                );
            }

            tree.flush();

            cout << "[PASS] 10,000 persistent random insertions\n";

            // Test 2: Search for all inserted keys.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                int32_t result = -1;

                check(
                    tree.search(key, result),
                    "Could not find inserted key"
                );

                check(
                    result == key * 10,
                    "Incorrect record ID returned"
                );
            }

            cout << "[PASS] Searching all 10,000 keys\n";

            // Test 3: Reject missing keys.
            int32_t result = -1;

            check(!tree.search(0, result), "Found missing key 0");
            check(!tree.search(10001, result), "Found missing key 10001");

            cout << "[PASS] Missing-key searches\n";

            // Test 4: Reject duplicate keys.
            check(
                !tree.insert(5000, 12345),
                "Duplicate key was accepted"
            );

            check(
                !tree.insert(1, 12345),
                "Duplicate first key was accepted"
            );

            check(
                !tree.insert(10000, 12345),
                "Duplicate last key was accepted"
            );

            cout << "[PASS] Duplicate key rejection\n";

            // Test 5: Verify sorted traversal through linked leaves.
            ostringstream capturedOutput;
            streambuf* originalOutput = cout.rdbuf();

            cout.rdbuf(capturedOutput.rdbuf());
            tree.printAll();
            cout.rdbuf(originalOutput);

            istringstream output(capturedOutput.str());

            int64_t previousKey = 0;
            int64_t currentKey;
            int printedCount = 0;

            while (output >> currentKey) {
                check(
                    currentKey > previousKey,
                    "Leaf traversal is not sorted"
                );

                previousKey = currentKey;
                printedCount++;
            }

            check(
                printedCount == TOTAL_KEYS,
                "Incorrect number of keys in leaf traversal"
            );

            check(
                previousKey == TOTAL_KEYS,
                "Incorrect final key in leaf traversal"
            );

            cout << "[PASS] Sorted linked-leaf traversal\n";
        }

        // Test 6: Reopen the database and recover the tree.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(16, disk);

            BPlusTree<int64_t, int32_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            // Verify keys after reopening.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++) {
                int32_t result = -1;

                check(
                    tree.search(key, result),
                    "Could not recover key after reopening"
                );

                check(
                    result == key * 10,
                    "Recovered record ID is incorrect"
                );
            }

            cout << "[PASS] Recovery of 10,000 keys after reopening\n";

            // Verify that duplicates remain rejected after reopening.
            check(
                !tree.insert(5000, 99999),
                "Duplicate key accepted after reopening"
            );

            // Insert another key after recovery.
            check(
                tree.insert(10001, 100010),
                "Insertion after reopening failed"
            );

            int32_t result = -1;

            check(
                tree.search(10001, result) && result == 100010,
                "Could not find key inserted after reopening"
            );

            tree.flush();

            cout << "[PASS] Insertions after reopening\n";
        }

        // Test 7: Reopen again and verify the latest insertion.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(16, disk);

            BPlusTree<int64_t, int32_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            int32_t result = -1;

            check(
                tree.search(10001, result),
                "Could not recover the latest inserted key"
            );

            check(
                result == 100010,
                "Latest recovered value is incorrect"
            );

            cout << "[PASS] Latest insertion survives another restart\n";
        }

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
