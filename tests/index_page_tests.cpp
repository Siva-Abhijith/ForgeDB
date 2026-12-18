
#include <bits/stdc++.h>
#include "index/index_page_manager.h"
#include "storage/page_allocator.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

// Creates a leaf page containing test data.
IndexPage makeLeafPage(uint32_t pageId, int64_t firstKey) {
    IndexPage page;

    page.header.pageId = pageId;
    page.header.parentPageId = INVALID_PAGE_ID;
    page.header.keyCount = 2;
    page.header.nextLeafPageId = INVALID_PAGE_ID;
    page.header.type = IndexPageType::LEAF;

    page.leafEntries[0] = {firstKey, 1000};
    page.leafEntries[1] = {firstKey + 10, 1010};

    return page;
}

// Creates an internal page containing test data.
IndexPage makeInternalPage(uint32_t pageId, int64_t firstKey) {
    IndexPage page;

    page.header.pageId = pageId;
    page.header.parentPageId = INVALID_PAGE_ID;
    page.header.keyCount = 2;
    page.header.nextLeafPageId = INVALID_PAGE_ID;
    page.header.type = IndexPageType::INTERNAL;

    page.internalEntries[0] = {firstKey};
    page.internalEntries[1] = {firstKey + 10};

    page.childPageIds[0] = 100;
    page.childPageIds[1] = 101;
    page.childPageIds[2] = 102;

    return page;
}

int main() {
    const string testFile = "index_page_manager_test.db";

    try {
        remove(testFile.c_str());

        // Test 1: Leaf page serialization.
        IndexPage leaf = makeLeafPage(10, 100);

        PageBuffer leafBuffer = serializeIndexPage(leaf);
        IndexPage loadedLeaf;

        check(
            deserializeIndexPage(leafBuffer, loadedLeaf),
            "Could not deserialize leaf page"
        );

        check(loadedLeaf.header.pageId == 10,
              "Incorrect leaf page ID");
        check(loadedLeaf.header.keyCount == 2,
              "Incorrect leaf key count");
        check(loadedLeaf.leafEntries[0].key == 100,
              "Incorrect leaf key");
        check(loadedLeaf.leafEntries[0].recordLocation == 1000,
              "Incorrect record location");

        cout << "[PASS] Leaf page serialization\n";

        // Test 2: Internal page serialization.
        IndexPage internal = makeInternalPage(20, 200);

        PageBuffer internalBuffer = serializeIndexPage(internal);
        IndexPage loadedInternal;

        check(
            deserializeIndexPage(internalBuffer, loadedInternal),
            "Could not deserialize internal page"
        );

        check(loadedInternal.header.pageId == 20,
              "Incorrect internal page ID");
        check(loadedInternal.internalEntries[1].key == 210,
              "Incorrect internal separator");
        check(loadedInternal.childPageIds[2] == 102,
              "Incorrect internal child page ID");

        cout << "[PASS] Internal page serialization\n";

        // Test 3: Preserve a key larger than the signed 32-bit range.
        IndexPage largeKeyPage = makeLeafPage(
            30,
            8123456789LL
        );

        PageBuffer largeKeyBuffer =
            serializeIndexPage(largeKeyPage);

        IndexPage recoveredLargeKeyPage;

        check(
            deserializeIndexPage(
                largeKeyBuffer,
                recoveredLargeKeyPage
            ),
            "Could not deserialize large 64-bit key"
        );

        check(
            recoveredLargeKeyPage.leafEntries[0].key == 8123456789LL,
            "64-bit index key was corrupted"
        );

        cout << "[PASS] 64-bit index key serialization\n";

        // Test 4: Reject an invalid magic number.
        PageBuffer invalidMagic = leafBuffer;
        invalidMagic[0] = 0;

        IndexPage invalidPage;

        check(
            !deserializeIndexPage(invalidMagic, invalidPage),
            "Invalid magic number was accepted"
        );

        cout << "[PASS] Invalid magic number rejection\n";

        // Test 5: Reject an unsupported format version.
        PageBuffer invalidVersion = leafBuffer;

        // Version is stored in bytes 4 through 7.
        invalidVersion[4] = 99;
        invalidVersion[5] = 0;
        invalidVersion[6] = 0;
        invalidVersion[7] = 0;

        check(
            !deserializeIndexPage(invalidVersion, invalidPage),
            "Unsupported version was accepted"
        );

        cout << "[PASS] Unsupported version rejection\n";

        // Test 6: Reject an excessive key count.
        PageBuffer invalidCount = leafBuffer;

        // Key count begins at byte offset 20.
        invalidCount[20] = 101;
        invalidCount[21] = 0;
        invalidCount[22] = 0;
        invalidCount[23] = 0;

        check(
            !deserializeIndexPage(invalidCount, invalidPage),
            "Invalid key count was accepted"
        );

        cout << "[PASS] Invalid key count rejection\n";

        // Test 7: Allocate five index pages using one shared allocator.
        vector<PageBuffer> originalBuffers;
        vector<uint32_t> allocatedPageIds;

        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            IndexPageManager manager(allocator, disk);

            for (uint32_t i = 0; i < 5; i++) {
                IndexPage page;

                if (i % 2 == 0) {
                    page = makeLeafPage(
                        INVALID_PAGE_ID,
                        static_cast<int64_t>(100) + i * 100
                    );
                }
                else {
                    page = makeInternalPage(
                        INVALID_PAGE_ID,
                        static_cast<int64_t>(200) + i * 100
                    );
                }

                uint32_t pageId = manager.allocatePage(page);

                allocatedPageIds.push_back(pageId);
                originalBuffers.push_back(serializeIndexPage(page));

                check(pageId == i,
                      "Unexpected allocated page ID");
            }

            check(disk.getPageCount() == 5,
                  "Expected five allocated pages");
        }

        cout << "[PASS] Five index pages allocated and written\n";

        // Test 8: Reopen the database and recover all five pages.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            IndexPageManager manager(allocator, disk);

            check(disk.getPageCount() == 5,
                  "Page count changed after reopening");

            for (size_t i = 0; i < allocatedPageIds.size(); i++) {
                IndexPage recoveredPage;

                check(
                    manager.readPage(allocatedPageIds[i], recoveredPage),
                    "Could not recover index page"
                );

                PageBuffer recoveredBuffer =
                    serializeIndexPage(recoveredPage);

                check(
                    recoveredBuffer == originalBuffers[i],
                    "Recovered page bytes do not match original bytes"
                );
            }
        }

        cout << "[PASS] Five pages survived database reopening\n";
        cout << "[PASS] Recovered pages are byte-identical\n";

        // Test 9: Overwrite an existing index page.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            IndexPageManager manager(allocator, disk);

            IndexPage updatedPage;

            check(
                manager.readPage(0, updatedPage),
                "Could not read page before updating"
            );

            updatedPage.leafEntries[0].key = 9999999999LL;

            // Update the 64-bit record location.
            updatedPage.leafEntries[0].recordLocation = 1999;

            manager.writePage(updatedPage);

            IndexPage recoveredPage;

            check(
                manager.readPage(0, recoveredPage),
                "Could not read updated page"
            );

            check(
                recoveredPage.leafEntries[0].key == 9999999999LL,
                "Updated 64-bit key was not persisted"
            );

            // Verify the updated record location survived recovery.
            check(
                recoveredPage.leafEntries[0].recordLocation == 1999,
                "Updated record location was not persisted"
            );
        }

        cout << "[PASS] Existing index page overwrite\n";

        // Test 10: Reject a read for a page that does not exist.
        {
            DiskManager disk(testFile);
            PageAllocator allocator(disk);
            IndexPageManager manager(allocator, disk);

            IndexPage missingPage;

            check(
                !manager.readPage(999, missingPage),
                "Missing index page was accepted"
            );
        }

        cout << "[PASS] Missing page rejection\n";

        remove(testFile.c_str());

        cout << "\nAll index page tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        remove(testFile.c_str());
        return 1;
    }
}
