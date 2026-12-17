
#include <bits/stdc++.h>
#include "index/index_metadata_manager.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    const string testFile = "index_metadata_test.db";

    try {
        remove(testFile.c_str());

        // Test 1: Metadata serialization.
        IndexMetadata metadata;
        metadata.pageId = 5;
        metadata.rootPageId = 8;
        metadata.indexId = 1;

        PageBuffer buffer = serializeIndexMetadata(metadata);

        IndexMetadata recovered;

        check(
            deserializeIndexMetadata(buffer, recovered),
            "Could not deserialize index metadata"
        );

        check(recovered.pageId == 5, "Incorrect metadata page ID");
        check(recovered.rootPageId == 8, "Incorrect root page ID");
        check(recovered.indexId == 1, "Incorrect index ID");

        cout << "[PASS] Metadata serialization\n";

        // Test 2: Reject an invalid magic number.
        PageBuffer invalidMagic = buffer;
        invalidMagic[0] = 0;

        check(
            !deserializeIndexMetadata(invalidMagic, recovered),
            "Invalid metadata magic number was accepted"
        );

        cout << "[PASS] Invalid metadata rejection\n";

        // Test 3: Create and persist metadata.
        uint32_t metadataPageId;
        uint32_t originalRootPageId;

        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            // Allocate a root page first.
            originalRootPageId = allocator.allocatePage();

            IndexMetadataManager manager(allocator, pool);

            IndexMetadata created = manager.createMetadata(
                1,
                originalRootPageId
            );

            metadataPageId = created.pageId;

            check(
                created.rootPageId == originalRootPageId,
                "Incorrect root page ID after metadata creation"
            );

            pool.flushAll();
        }

        cout << "[PASS] Metadata creation and persistence\n";

        // Test 4: Reopen the database and recover metadata.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            IndexMetadataManager manager(allocator, pool);
            IndexMetadata loaded;

            check(
                manager.loadMetadata(metadataPageId, loaded),
                "Could not recover metadata after reopening"
            );

            check(
                loaded.rootPageId == originalRootPageId,
                "Recovered root page ID is incorrect"
            );

            check(loaded.indexId == 1, "Recovered index ID is incorrect");

            cout << "[PASS] Metadata recovery after reopening\n";

            // Test 5: Update the root page ID.
            uint32_t newRootPageId = allocator.allocatePage();

            manager.updateRoot(loaded, newRootPageId);

            check(
                loaded.rootPageId == newRootPageId,
                "Root page ID was not updated in memory"
            );

            pool.flushAll();

            cout << "[PASS] Root page ID update\n";
        }

        // Test 6: Verify the updated root survives another reopening.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            BufferPoolManager pool(3, disk);

            IndexMetadataManager manager(allocator, pool);
            IndexMetadata loaded;

            check(
                manager.loadMetadata(metadataPageId, loaded),
                "Could not reload updated metadata"
            );

            check(
                loaded.rootPageId == 2,
                "Updated root page ID was not persisted"
            );

            cout << "[PASS] Updated root recovery\n";
        }

        remove(testFile.c_str());

        cout << "\nAll index metadata tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        remove(testFile.c_str());
        return 1;
    }
}
