#include <bits/stdc++.h>
#include <chrono>
#include "index/b_plus_tree.h"
#include "storage/record_location.h"
#include "storage/recovery_manager.h"

using namespace std;

// Reports elapsed wall-clock time for one test section.
class ScopedTimer
{
private:
    string label;
    chrono::steady_clock::time_point started;

public:
    explicit ScopedTimer(const string &sectionName)
        : label(sectionName), started(chrono::steady_clock::now())
    {
    }

    ~ScopedTimer()
    {
        const auto elapsed = chrono::duration_cast<chrono::milliseconds>(
            chrono::steady_clock::now() - started);
        cout << "[TIME] " << label << ": "
             << elapsed.count() << " ms\n";
    }
};

// Checks whether a test condition succeeds.
void check(bool condition, const string &message)
{
    if (!condition)
    {
        throw runtime_error(message);
    }
}


// Exercise page eviction with a genuinely small buffer pool.
void testSmallBufferPoolEviction()
{
    const string testFile = "b_plus_tree_small_pool_test.db";
    const int TOTAL_KEYS = 1000;
    const uint32_t ROOT_PAGE_ID = 1;
    uint32_t metadataPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());

    try
    {
        vector<int64_t> keys(TOTAL_KEYS);
        iota(keys.begin(), keys.end(), 1);
        mt19937 generator(2026);
        shuffle(keys.begin(), keys.end(), generator);

        // Three frames force dirty and clean page eviction.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);
            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, ROOT_PAGE_ID);

            metadataPageId = tree.getMetadataPageId();

            for (int64_t key : keys)
            {
                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Small-buffer insertion failed");
            }

            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;
                check(
                    tree.search(key, result) &&
                        result == static_cast<uint64_t>(key * 10),
                    "Small-buffer lookup failed");
            }

            tree.flush();
        }

        // Reopen with the same constrained pool and verify recovery.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);
            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, ROOT_PAGE_ID, metadataPageId);

            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;
                check(
                    tree.search(key, result) &&
                        result == static_cast<uint64_t>(key * 10),
                    "Small-buffer recovery failed");
            }

            tree.flush();
        }

        cout << "[PASS] Three-frame eviction and 1,000-key restart recovery\n";
        remove(testFile.c_str());
    }
    catch (...)
    {
        remove(testFile.c_str());
        throw;
    }
}

// Test B+ tree behavior under ascending and descending insertion orders.
void testOrderedInsertions(bool ascending)
{
    const string testFile = ascending
                                ? "b_plus_tree_ascending_test.db"
                                : "b_plus_tree_descending_test.db";

    const int TOTAL_KEYS = 5000;
    const uint32_t METADATA_PAGE_ID = 1;

    remove(testFile.c_str());

    try
    {
        uint32_t metadataPageId = INVALID_PAGE_ID;

        // Create a fresh tree with a small buffer pool.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                METADATA_PAGE_ID);

            metadataPageId = tree.getMetadataPageId();

            // Insert keys in the selected order.
            for (int i = 0; i < TOTAL_KEYS; i++)
            {
                int64_t key = ascending
                                  ? i + 1
                                  : TOTAL_KEYS - i;

                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Ordered insertion failed");
            }

            // Verify every inserted key.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Ordered insertion key could not be found");

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Ordered insertion returned incorrect value");
            }

            tree.flush();
        }

        // Reopen the tree and verify persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                METADATA_PAGE_ID,
                metadataPageId);

            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Ordered key missing after restart");

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Ordered key value changed after restart");
            }

            tree.flush();
        }

        cout << "[PASS] "
             << (ascending ? "Ascending" : "Descending")
             << " insertion of " << TOTAL_KEYS
             << " keys and restart recovery\n";

        remove(testFile.c_str());
    }
    catch (...)
    {
        remove(testFile.c_str());
        throw;
    }
}

// Stress-test random deletion and measure each persistence stage separately.
void testRandomDeletions()
{
    const string testFile = "b_plus_tree_random_delete_test.db";
    const int TOTAL_KEYS = 10000;

    // Generate a reproducible random deletion order.
    vector<int64_t> keys(TOTAL_KEYS);
    iota(keys.begin(), keys.end(), 1);

    mt19937 generator(12345);
    shuffle(keys.begin(), keys.end(), generator);

    // Keep deleted-key membership checks constant-time.
    unordered_set<int64_t> deletedKeys(
        keys.begin(),
        keys.begin() + TOTAL_KEYS / 2
    );

    uint32_t metadataPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());

    try
    {
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);

            // Keep the large stress test away from frequent eviction.
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1
            );

            metadataPageId = tree.getMetadataPageId();

            // Measure initial insertion independently.
            {
                ScopedTimer timer("Random deletion test: 10,000 insertions");

                for (int64_t key = 1; key <= TOTAL_KEYS; key++)
                {
                    check(
                        tree.insert(key, static_cast<uint64_t>(key * 10)),
                        "Initial insertion failed during deletion test"
                    );
                }
            }

            // Measure random deletion independently.
            {
                ScopedTimer timer("Random deletion test: 5,000 deletions");

                for (int i = 0; i < TOTAL_KEYS / 2; i++)
                {
                    check(
                        tree.erase(keys[i]),
                        "Random deletion failed"
                    );
                }
            }

            // Verify the tree before restarting.
            {
                ScopedTimer timer("Random deletion test: pre-restart verification");

                uint64_t result = 0;

                for (int64_t key = 1; key <= TOTAL_KEYS; key++)
                {
                    bool wasDeleted = deletedKeys.count(key) != 0;
                    bool found = tree.search(key, result);

                    check(
                        found != wasDeleted,
                        "Random deletion produced incorrect search state"
                    );

                    if (found)
                    {
                        check(
                            result == static_cast<uint64_t>(key * 10),
                            "Surviving key returned incorrect value"
                        );
                    }
                }
            }

            // Measure durable writes separately.
            {
                ScopedTimer timer("Random deletion test: first flush");
                tree.flush();
            }
        }

        cout << "[PASS] 5,000 random deletions and survivor verification\n";

        // Reopen and verify that deletion state survived persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId
            );

            {
                ScopedTimer timer("Random deletion test: restart verification");

                uint64_t result = 0;

                for (int64_t key = 1; key <= TOTAL_KEYS; key++)
                {
                    bool wasDeleted = deletedKeys.count(key) != 0;
                    bool found = tree.search(key, result);

                    check(
                        found != wasDeleted,
                        "Random deletion state changed after restart"
                    );

                    if (found)
                    {
                        check(
                            result == static_cast<uint64_t>(key * 10),
                            "Surviving key value changed after restart"
                        );
                    }
                }
            }

            // This should be quick if verification did not modify pages.
            {
                ScopedTimer timer("Random deletion test: second flush");
                tree.flush();
            }
        }

        cout << "[PASS] Random deletion persistence after restart\n";

        remove(testFile.c_str());
    }
    catch (...)
    {
        remove(testFile.c_str());
        throw;
    }
}
// Verify that metadata, page allocation, and inserted keys survive
// several consecutive database reopen cycles.
void testRepeatedRestarts()
{
    const string testFile = "b_plus_tree_repeated_restart_test.db";
    const uint32_t ROOT_PAGE_ID = 1;
    const int CYCLES = 5;
    const int KEYS_PER_CYCLE = 1000;

    uint32_t metadataPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());

    try
    {
        // Create the initial tree and remember its metadata page.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, ROOT_PAGE_ID);

            metadataPageId = tree.getMetadataPageId();
            tree.flush();
        }

        // Each cycle reopens the same tree, verifies old keys,
        // inserts another group, and persists the changes.
        for (int cycle = 0; cycle < CYCLES; cycle++)
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, ROOT_PAGE_ID, metadataPageId);

            const int previousKeys = cycle * KEYS_PER_CYCLE;

            // Verify every key inserted in earlier cycles.
            for (int i = 1; i <= previousKeys; i++)
            {
                uint64_t result = 0;

                check(
                    tree.search(i, result),
                    "Previously inserted key missing after restart");

                check(
                    result == static_cast<uint64_t>(i * 10),
                    "Previously inserted value changed after restart");
            }

            // Insert a fresh group of keys.
            for (int i = previousKeys + 1;
                 i <= previousKeys + KEYS_PER_CYCLE;
                 i++)
            {
                check(
                    tree.insert(i, static_cast<uint64_t>(i * 10)),
                    "Insertion failed during repeated restart test");
            }

            tree.flush();
        }

        // Final reopen: verify all 5,000 keys.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, ROOT_PAGE_ID, metadataPageId);

            for (int i = 1; i <= CYCLES * KEYS_PER_CYCLE; i++)
            {
                uint64_t result = 0;

                check(
                    tree.search(i, result),
                    "Key missing after final repeated restart");

                check(
                    result == static_cast<uint64_t>(i * 10),
                    "Value incorrect after final repeated restart");
            }

            tree.flush();
        }

        cout << "[PASS] Five repeated restart cycles with 5,000 keys\n";

        remove(testFile.c_str());
    }
    catch (...)
    {
        remove(testFile.c_str());
        throw;
    }
}

void testInterruptedBPlusTreeSplitRecovery()
{
    const string testFile = "b_plus_tree_interrupted_split_test.db";
    const string walFile = testFile + ".wal";
    const uint32_t INDEX_ID = 2;
    uint32_t metadataPageId = INVALID_PAGE_ID;
    uint32_t originalRootPageId = INVALID_PAGE_ID;
    uint32_t abandonedRightLeafPageId = INVALID_PAGE_ID;
    uint32_t abandonedNewRootPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());
    remove(walFile.c_str());

    try
    {
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            WalManager wal(walFile);
            BufferPoolManager pool(32, disk, &wal);
            TransactionManager transactions(wal);

            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, transactions, INDEX_ID);

            metadataPageId = tree.getMetadataPageId();
            originalRootPageId = tree.getRootPageId();

            check(tree.insert(10, 100), "Could not create split recovery key 10");
            check(tree.insert(20, 200), "Could not create split recovery key 20");
            check(tree.insert(30, 300), "Could not create split recovery key 30");
            tree.flush();

            // Simulate the page changes made during a split, but deliberately
            // leave the transaction incomplete to represent a process crash.
            const uint32_t rightLeafPageId = allocator.allocatePage();
            const uint32_t newRootPageId = allocator.allocatePage();
            abandonedRightLeafPageId = rightLeafPageId;
            abandonedNewRootPageId = newRootPageId;

            IndexPage leftLeaf;
            leftLeaf.header.pageId = originalRootPageId;
            leftLeaf.header.parentPageId = newRootPageId;
            leftLeaf.header.keyCount = 1;
            leftLeaf.header.nextLeafPageId = rightLeafPageId;
            leftLeaf.header.type = IndexPageType::LEAF;
            leftLeaf.leafEntries[0] = {10, 100};

            IndexPage rightLeaf;
            rightLeaf.header.pageId = rightLeafPageId;
            rightLeaf.header.parentPageId = newRootPageId;
            rightLeaf.header.keyCount = 2;
            rightLeaf.header.type = IndexPageType::LEAF;
            rightLeaf.leafEntries[0] = {20, 200};
            rightLeaf.leafEntries[1] = {30, 300};

            IndexPage newRoot;
            newRoot.header.pageId = newRootPageId;
            newRoot.header.parentPageId = INVALID_PAGE_ID;
            newRoot.header.keyCount = 1;
            newRoot.header.type = IndexPageType::INTERNAL;
            newRoot.internalEntries[0].key = 20;
            newRoot.childPageIds[0] = originalRootPageId;
            newRoot.childPageIds[1] = rightLeafPageId;

            IndexMetadata changedMetadata;
            changedMetadata.pageId = metadataPageId;
            changedMetadata.rootPageId = newRootPageId;
            changedMetadata.indexId = INDEX_ID;

            auto transaction = transactions.beginTransaction();
            const uint64_t transactionId = transaction->getTransactionId();

            transactions.updatePage(
                transactionId, pool, originalRootPageId,
                serializeIndexPage(leftLeaf));
            transactions.updatePage(
                transactionId, pool, rightLeafPageId,
                serializeIndexPage(rightLeaf));
            transactions.updatePage(
                transactionId, pool, newRootPageId,
                serializeIndexPage(newRoot));
            transactions.updatePage(
                transactionId, pool, metadataPageId,
                serializeIndexMetadata(changedMetadata));

            // Force uncommitted page images to disk. WAL must be durable first.
            pool.flushAll();
            check(
                transactions.getActiveTransactionCount() == 1,
                "Interrupted split transaction unexpectedly closed");
            // No COMMIT or ABORT: leaving scope simulates process termination.
        }

        {
            DiskManager disk(testFile);
            WalManager wal(walFile);
            RecoveryManager recovery(wal, disk);
            recovery.recover();

            PageAllocator allocator(disk);
            BufferPoolManager pool(32, disk, &wal);
            TransactionManager transactions(wal);
            BPlusTree<int64_t, uint64_t> tree(
                allocator, pool, transactions, INDEX_ID, metadataPageId);

            check(
                tree.getRootPageId() == originalRootPageId,
                "Recovery did not restore the original B+ tree root");

            for (const auto& entry : vector<pair<int64_t, uint64_t>>{
                     {10, 100}, {20, 200}, {30, 300}})
            {
                uint64_t result = 0;
                check(
                    tree.search(entry.first, result) && result == entry.second,
                    "Recovery damaged a key from the original B+ tree");
            }

            check(
                transactions.getActiveTransactionCount() == 0,
                "Recovery left an active transaction after interrupted split");

            // Failed split pages are intentionally not reclaimed. The append-only
            // allocator must never hand either abandoned page ID out again.
            const uint32_t nextPageId = allocator.allocatePage();
            check(
                nextPageId > max(
                    abandonedRightLeafPageId,
                    abandonedNewRootPageId),
                "Allocator reused a page reserved by the interrupted split");
        }

        remove(testFile.c_str());
        remove(walFile.c_str());
        cout << "[PASS] Interrupted B+ tree split is undone during WAL recovery\n";
    }
    catch (...)
    {
        remove(testFile.c_str());
        remove(walFile.c_str());
        throw;
    }
}

void testTransactionalBPlusTree()
{
    const string testFile = "b_plus_tree_transaction_test.db";
    const string walFile = testFile + ".wal";
    const uint32_t INDEX_ID = 1;
    const int TOTAL_KEYS = 250;

    uint32_t metadataPageId = INVALID_PAGE_ID;

    remove(testFile.c_str());
    remove(walFile.c_str());

    try
    {
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            WalManager wal(walFile);
            BufferPoolManager pool(128, disk, &wal);
            TransactionManager transactions(wal);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                transactions,
                INDEX_ID
            );

            metadataPageId = tree.getMetadataPageId();

            check(
                tree.insert(100, 1000),
                "Transactional insert failed"
            );

            check(
                transactions.getActiveTransactionCount() == 0,
                "Insert transaction was not closed"
            );

            uint64_t result = 0;

            check(
                tree.search(100, result) && result == 1000,
                "Committed transactional insert was not searchable"
            );

            check(
                tree.erase(100),
                "Transactional delete failed"
            );

            check(
                transactions.getActiveTransactionCount() == 0,
                "Delete transaction was not closed"
            );

            check(
                !tree.search(100, result),
                "Committed transactional delete did not remove key"
            );

            // More than one leaf's capacity forces a leaf split and a root
            // update. A further batch forces additional leaf splits.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                if (key == 100)
                {
                    continue;
                }

                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Transactional split insertion failed"
                );
            }

            check(
                transactions.getActiveTransactionCount() == 0,
                "A split transaction was not closed"
            );

            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                if (key == 100)
                {
                    continue;
                }

                check(
                    tree.search(key, result) &&
                        result == static_cast<uint64_t>(key * 10),
                    "Transactional split tree lookup failed before restart"
                );
            }

            // Intentionally do not flush the buffer pool. The committed WAL
            // must reconstruct the split pages and root metadata on restart.
        }

        {
            DiskManager disk(testFile);
            WalManager wal(walFile);
            RecoveryManager recovery(wal, disk);
            recovery.recover();

            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk, &wal);
            TransactionManager transactions(wal);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                transactions,
                INDEX_ID,
                metadataPageId
            );

            uint64_t result = 0;

            check(
                !tree.search(100, result),
                "Deleted key returned after reopening"
            );

            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                if (key == 100)
                {
                    continue;
                }

                check(
                    tree.search(key, result) &&
                        result == static_cast<uint64_t>(key * 10),
                    "Committed split key missing or damaged after recovery"
                );
            }

            check(
                transactions.getActiveTransactionCount() == 0,
                "Recovery left an active B+ tree transaction"
            );
        }

        remove(testFile.c_str());
        remove(walFile.c_str());

        cout << "[PASS] Transactional B+ tree splits and WAL recovery after reopen\n";
    }
    catch (...)
    {
        remove(testFile.c_str());
        remove(walFile.c_str());
        throw;
    }
}

int main()
{
    const string testFile = "persistent_b_plus_tree_test.db";

    const int TOTAL_KEYS = 10000;

    const int64_t MIN_KEY = numeric_limits<int64_t>::min();
    const int64_t MAX_KEY = numeric_limits<int64_t>::max();

    const int64_t LARGE_NEGATIVE_KEY = -8123456789LL;
    const int64_t LARGE_POSITIVE_KEY = 8123456789LL;

    uint32_t metadataPageId = INVALID_PAGE_ID;

    try
    {
        // Test packed page/slot locations across the full 32-bit ranges.
        const uint32_t testPageId = 0xFEDCBA98U;
        const uint32_t testSlotId = 0x87654321U;
        const uint64_t packedLocation =
            encodeRecordLocation(testPageId, testSlotId);

        check(
            decodeRecordPageId(packedLocation) == testPageId,
            "Packed record page ID did not round-trip");

        check(
            decodeRecordSlotId(packedLocation) == testSlotId,
            "Packed record slot ID did not round-trip");

        check(
            packedLocation > static_cast<uint64_t>(
                                 numeric_limits<uint32_t>::max()),
            "Packed record location did not retain 64-bit range");

        cout << "[PASS] 64-bit record-location packing and unpacking\n";

        remove(testFile.c_str());

        // Test 1: Insert keys using a very small buffer pool.
        {
            ScopedTimer timer("Main test: build, searches, traversal, and flush");
            DiskManager disk(testFile);
            PageAllocator allocator(disk);

            // A larger pool keeps this full-scale correctness test focused
            // on B+ tree behavior rather than repeated synchronous disk flushes.
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1);

            metadataPageId = tree.getMetadataPageId();

            // Insert extreme and large 64-bit keys.
            check(
                tree.insert(MIN_KEY, packedLocation),
                "Could not insert minimum 64-bit key");

            check(
                tree.insert(LARGE_NEGATIVE_KEY, 7002),
                "Could not insert large negative key");

            check(
                tree.insert(LARGE_POSITIVE_KEY, 7003),
                "Could not insert large positive key");

            check(
                tree.insert(MAX_KEY, 7004),
                "Could not insert maximum 64-bit key");

            cout << "[PASS] Extreme 64-bit key insertions\n";

            // Generate ordinary keys from 1 to 10,000.
            vector<int64_t> keys(TOTAL_KEYS);

            iota(keys.begin(), keys.end(), 1);

            // Shuffle keys using a fixed seed.
            mt19937 generator(42);
            shuffle(keys.begin(), keys.end(), generator);

            // Insert ordinary keys in random order.
            for (int64_t key : keys)
            {
                check(
                    tree.insert(key, static_cast<uint64_t>(key * 10)),
                    "Random insertion failed");
            }

            cout << "[PASS] 10,000 random insertions with 128 frames\n";

            // Test 2: Search for every ordinary key.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Could not find inserted key");

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Incorrect value returned");
            }

            cout << "[PASS] Searching all 10,000 ordinary keys\n";

            // Test 3: Search for extreme keys.
            uint64_t result = 0;

            check(
                tree.search(MIN_KEY, result) && result == packedLocation,
                "Minimum 64-bit key lookup failed");

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                    result == 7002,
                "Large negative key lookup failed");

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                    result == 7003,
                "Large positive key lookup failed");

            check(
                tree.search(MAX_KEY, result) && result == 7004,
                "Maximum 64-bit key lookup failed");

            cout << "[PASS] Extreme 64-bit key searches\n";

            // Test 4: Reject missing keys.
            check(
                !tree.search(0, result),
                "Found missing key 0");

            check(
                !tree.search(10001, result),
                "Found missing key 10001");

            cout << "[PASS] Missing-key searches\n";

            // Test 5: Reject duplicate keys.
            check(
                !tree.insert(5000, 12345),
                "Duplicate key was accepted");

            check(
                !tree.insert(MIN_KEY, 12345),
                "Duplicate minimum key was accepted");

            check(
                !tree.insert(MAX_KEY, 12345),
                "Duplicate maximum key was accepted");

            cout << "[PASS] Duplicate key rejection\n";

            // Test 6: Verify sorted traversal through linked leaves.
            ostringstream capturedOutput;
            streambuf *originalOutput = cout.rdbuf();

            cout.rdbuf(capturedOutput.rdbuf());

            tree.printAll();

            cout.rdbuf(originalOutput);

            istringstream output(capturedOutput.str());

            int64_t previousKey = MIN_KEY;
            int64_t currentKey;
            int printedCount = 0;

            bool firstKey = true;

            while (output >> currentKey)
            {
                if (!firstKey)
                {
                    check(
                        currentKey > previousKey,
                        "Leaf traversal is not sorted");
                }

                previousKey = currentKey;
                firstKey = false;
                printedCount++;
            }

            check(
                printedCount == TOTAL_KEYS + 4,
                "Incorrect number of keys in leaf traversal");

            check(
                previousKey == MAX_KEY,
                "Incorrect final key in leaf traversal");

            cout << "[PASS] Sorted traversal including extreme keys\n";

            // Persist all remaining dirty pages.
            tree.flush();
        }

        // Test 7: Reopen the database and recover all keys.
        {
            ScopedTimer timer("Main test: final persistence verification");
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId);

            // Recover all ordinary keys.
            for (int64_t key = 1; key <= TOTAL_KEYS; key++)
            {
                uint64_t result = 0;

                check(
                    tree.search(key, result),
                    "Could not recover key after reopening");

                check(
                    result == static_cast<uint64_t>(key * 10),
                    "Recovered value is incorrect");
            }

            // Recover the extreme keys.
            uint64_t result = 0;

            check(
                tree.search(MIN_KEY, result) && result == packedLocation,
                "Could not recover minimum key");

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                    result == 7002,
                "Could not recover large negative key");

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                    result == 7003,
                "Could not recover large positive key");

            check(
                tree.search(MAX_KEY, result) && result == 7004,
                "Could not recover maximum key");

            cout << "[PASS] Recovery of all keys after reopening\n";

            // Duplicates must remain rejected after reopening.
            check(
                !tree.insert(5000, 99999),
                "Duplicate key accepted after reopening");

            // Insert another key after recovery.
            check(
                tree.insert(10001, 100010),
                "Insertion after reopening failed");

            check(
                tree.search(10001, result) && result == 100010,
                "Could not find key inserted after reopening");

            cout << "[PASS] Insertions after reopening\n";

            // Test 8: Delete existing keys.
            check(
                tree.erase(5000),
                "Could not delete an existing key");

            check(
                !tree.search(5000, result),
                "Deleted key is still searchable");

            // Deleting an already deleted key must return false.
            check(
                !tree.erase(5000),
                "Deleting an already deleted key should return false");

            // Delete keys at different positions in the key range.
            check(
                tree.erase(1),
                "Could not delete the first ordinary key");

            check(
                tree.erase(10001),
                "Could not delete the latest inserted key");

            // Delete extreme 64-bit keys.
            check(
                tree.erase(MIN_KEY),
                "Could not delete minimum 64-bit key");

            check(
                tree.erase(MAX_KEY),
                "Could not delete maximum 64-bit key");

            // Verify deleted keys are no longer searchable.
            check(
                !tree.search(5000, result),
                "Deleted key 5000 is still searchable");

            check(
                !tree.search(1, result),
                "Deleted key 1 is still searchable");

            check(
                !tree.search(10001, result),
                "Deleted key 10001 is still searchable");

            check(
                !tree.search(MIN_KEY, result),
                "Deleted minimum key is still searchable");

            check(
                !tree.search(MAX_KEY, result),
                "Deleted maximum key is still searchable");

            // Verify neighboring keys remain searchable.
            check(
                tree.search(2, result) && result == 20,
                "Neighboring key 2 was damaged by deletion");

            check(
                tree.search(5001, result) && result == 50010,
                "Neighboring key 5001 was damaged by deletion");

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                    result == 7002,
                "Large negative key was damaged by deletion");

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                    result == 7003,
                "Large positive key was damaged by deletion");

            cout << "[PASS] Lazy deletion and neighboring-key searches\n";

            // Persist the deletions.
            tree.flush();
        }

        // Test 9: Reopen again and verify insertion and deletion persistence.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(128, disk);

            BPlusTree<int64_t, uint64_t> tree(
                allocator,
                pool,
                1,
                metadataPageId);

            uint64_t result = 0;

            // Verify deleted keys remain absent after reopening.
            check(
                !tree.search(5000, result),
                "Deleted key 5000 returned after reopening");

            check(
                !tree.search(1, result),
                "Deleted key 1 returned after reopening");

            check(
                !tree.search(10001, result),
                "Deleted key 10001 returned after reopening");

            check(
                !tree.search(MIN_KEY, result),
                "Deleted minimum key returned after reopening");

            check(
                !tree.search(MAX_KEY, result),
                "Deleted maximum key returned after reopening");

            // Verify keys that were not deleted still exist.
            check(
                tree.search(2, result) && result == 20,
                "Neighboring key 2 was lost after reopening");

            check(
                tree.search(5001, result) && result == 50010,
                "Neighboring key 5001 was lost after reopening");

            check(
                tree.search(LARGE_NEGATIVE_KEY, result) &&
                    result == 7002,
                "Large negative key was lost after reopening");

            check(
                tree.search(LARGE_POSITIVE_KEY, result) &&
                    result == 7003,
                "Large positive key was lost after reopening");

            // The newly inserted key was deleted before this restart.
            check(
                !tree.search(10001, result),
                "Deleted latest insertion returned after reopening");

            cout << "[PASS] Deletions survive database reopening\n";
            cout << "[PASS] Remaining keys survive database reopening\n";

            tree.flush();
        }
        // Preserve constrained-buffer eviction coverage in a focused test.
        {
            ScopedTimer timer("Three-frame eviction test");
            testSmallBufferPoolEviction();
        }

        // Test insertion orders that can expose different split patterns.
        {
            ScopedTimer timer("Ascending insertion test");
            testOrderedInsertions(true);
        }
        {
            ScopedTimer timer("Descending insertion test");
            testOrderedInsertions(false);
        }

        // Test random deletion and surviving-key integrity.
        {
            ScopedTimer timer("Random deletion and restart test");
            testRandomDeletions();
        }
        // Test repeated database reopen cycles.
        {
            ScopedTimer timer("Repeated restart test");
            testRepeatedRestarts();
        }
        
        {
            ScopedTimer timer("Transactional B+ tree test");
            testTransactionalBPlusTree();
            testInterruptedBPlusTreeSplitRecovery();
        }
        remove(testFile.c_str());

        cout << "\nAll persistent B+ tree tests passed.\n";

        return 0;
    }
    catch (const exception &error)
    {
        cerr << "\n[FAIL] " << error.what() << '\n';

        remove(testFile.c_str());

        return 1;
    }
}