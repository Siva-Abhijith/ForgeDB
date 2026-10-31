
#include <bits/stdc++.h>                 // Provides standard C++ utilities
#include "../src/storage/page.h"         // Provides Page and serialization functions
#include "../src/storage/disk_manager.h" // Provides DiskManager
#include "../src/storage/buffer_pool_manager.h" // Provides BufferPoolManager

using namespace std;

int main()
{
    // Test 1: A new page should start empty
    Page page;

    if (page.header.recordCount != 0)
    {
        cerr << "FAIL: New page is not empty\n";
        return 1;
    }

    // Test 2: Insert a record into the page
    if (!page.insertRecord(1, "Alice"))
    {
        cerr << "FAIL: Could not insert record\n";
        return 1;
    }

    // Test 3: Read the inserted record back
    Record record;

    if (!page.readRecord(0, record))
    {
        cerr << "FAIL: Could not read record\n";
        return 1;
    }

    // Check that the record contains the expected values
    if (record.id != 1 || string(record.name) != "Alice")
    {
        cerr << "FAIL: Record contents are incorrect\n";
        return 1;
    }

    // Test 4: Serialize the page into a fixed-size byte buffer
    PageBuffer buffer = serializePage(page);

    // Deserialize the bytes into a separate page object
    Page restoredPage;

    if (!deserializePage(buffer, restoredPage))
    {
        cerr << "FAIL: Could not deserialize page\n";
        return 1;
    }

    // Check that the restored page contains the record
    if (!restoredPage.readRecord(0, record))
    {
        cerr << "FAIL: Could not read restored record\n";
        return 1;
    }

    // Verify that serialization preserved the record
    if (record.id != 1 || string(record.name) != "Alice")
    {
        cerr << "FAIL: Restored record contents are incorrect\n";
        return 1;
    }

    // Test 5: Write a page to disk and reopen the file
    const string testFile = "storage_test.db";

    {
        // Create a DiskManager for the temporary test database
        DiskManager disk(testFile);

        // Prepare a page containing a test record
        Page pageToSave;

        if (!pageToSave.insertRecord(42, "DiskTest"))
        {
            cerr << "FAIL: Could not prepare disk test record\n";
            return 1;
        }

        // Serialize the page before writing its bytes to disk
        PageBuffer diskBuffer = serializePage(pageToSave);

        // Write page zero to the database file
        disk.writePage(0, diskBuffer.data());
    }

    {
        // Reopen the same database file with a new DiskManager
        DiskManager disk(testFile);

        // Allocate a buffer to receive the page bytes
        PageBuffer diskBuffer{};

        // Read page zero from disk
        disk.readPage(0, diskBuffer.data());

        // Deserialize the bytes into a page object
        Page loadedPage;

        if (!deserializePage(diskBuffer, loadedPage))
        {
            cerr << "FAIL: Could not deserialize disk page\n";
            return 1;
        }

        // Read the record recovered from disk
        if (!loadedPage.readRecord(0, record))
        {
            cerr << "FAIL: Could not read record from disk\n";
            return 1;
        }

        // Verify that the record survived the disk round trip
        if (record.id != 42 || string(record.name) != "DiskTest")
        {
            cerr << "FAIL: Disk record contents do not match\n";
            return 1;
        }
    }

    // Test 6: Fetching the same page twice should reuse its memory frame
    {
        // Open the test database containing page zero
        DiskManager disk(testFile);

        // Create a buffer pool with room for two pages
        BufferPoolManager pool(2, disk);

        // Fetch page zero for the first time
        PageBuffer* first = pool.fetchPage(0);

        // Verify that the page was loaded successfully
        if (first == nullptr)
        {
            cerr << "FAIL: Could not fetch page from disk\n";
            remove(testFile.c_str());
            return 1;
        }

        // Fetch the same page a second time
        PageBuffer* second = pool.fetchPage(0);

        // Both pointers should refer to the same cached frame
        if (first != second)
        {
            cerr << "FAIL: Cached page did not reuse its frame\n";
            remove(testFile.c_str());
            return 1;
        }

        // The pool should contain only one occupied frame
        if (pool.getUsedFrameCount() != 1)
        {
            cerr << "FAIL: Unexpected number of occupied frames\n";
            remove(testFile.c_str());
            return 1;
        }

        // Verify that the cached page contains the expected record
        Page cachedPage;

        if (!deserializePage(*first, cachedPage))
        {
            cerr << "FAIL: Could not deserialize cached page\n";
            remove(testFile.c_str());
            return 1;
        }

        if (!cachedPage.readRecord(0, record))
        {
            cerr << "FAIL: Could not read cached record\n";
            remove(testFile.c_str());
            return 1;
        }

        if (record.id != 42 || string(record.name) != "DiskTest")
        {
            cerr << "FAIL: Cached record contents are incorrect\n";
            remove(testFile.c_str());
            return 1;
        }
        
    }
    
    // Test 7: FIFO eviction must save dirty pages before replacing them
    {
        // Open the existing temporary database file
        DiskManager disk(testFile);

        // Prepare page one so the buffer pool can load it
        Page secondPage;
        secondPage.insertRecord(51, "SecondPage");
        PageBuffer secondBuffer = serializePage(secondPage);
        disk.writePage(1, secondBuffer.data());

        // Prepare page two for the eviction test
        Page thirdPage;
        thirdPage.insertRecord(52, "ThirdPage");
        PageBuffer thirdBuffer = serializePage(thirdPage);
        disk.writePage(2, thirdBuffer.data());

        // Create a pool that can hold only two pages
        BufferPoolManager pool(2, disk);

        // Load page zero first, then page one
        PageBuffer* firstPage = pool.fetchPage(0);
        PageBuffer* secondCachedPage = pool.fetchPage(1);

        // Both frames should now be occupied
        if (firstPage == nullptr || secondCachedPage == nullptr ||
            pool.getUsedFrameCount() != 2) {
            cerr << "FAIL: Could not fill the buffer pool\n";
            return 1;
        }

        // Change page zero in memory
        Page modifiedPage;
        modifiedPage.insertRecord(99, "UpdatedData");
        *firstPage = serializePage(modifiedPage);

        // Tell the pool that page zero has unsaved changes
        if (!pool.markDirty(0)) {
            cerr << "FAIL: Could not mark page dirty\n";
            return 1;
        }

        // Page two forces FIFO to evict page zero, the oldest page
        PageBuffer* thirdCachedPage = pool.fetchPage(2);

        // Confirm that the new page was loaded successfully
        if (thirdCachedPage == nullptr) {
            cerr << "FAIL: Could not fetch page after eviction\n";
            return 1;
        }

        // The pool should still contain exactly two pages
        if (pool.getUsedFrameCount() != 2) {
            cerr << "FAIL: Incorrect frame count after eviction\n";
            return 1;
        }

        // Page zero should no longer be in the cache
        if (pool.markDirty(0)) {
            cerr << "FAIL: Evicted page still appears cached\n";
            return 1;
        }

        // Read page zero directly from disk to verify persistence
        PageBuffer savedBuffer{};

        disk.readPage(0, savedBuffer.data());

        Page savedPage;

        if (!deserializePage(savedBuffer, savedPage)) {
            cerr << "FAIL: Could not deserialize evicted page\n";
            return 1;
        }

        // Confirm the modified record was saved before eviction
        if (!savedPage.readRecord(0, record)) {
            cerr << "FAIL: Could not read saved page record\n";
            return 1;
        }

        if (record.id != 99 || string(record.name) != "UpdatedData") {
            cerr << "FAIL: Dirty page changes were lost during eviction\n";
            return 1;
        }
    }

    // Remove the temporary database file after all tests finish
    if (remove(testFile.c_str()) != 0)
    {
        cerr << "WARNING: Could not remove temporary test file\n";
    }

    // Report success only after every test has passed
    cout << "All storage tests passed.\n";

    return 0;
}
