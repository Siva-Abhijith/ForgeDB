
#include <bits/stdc++.h>                 // Provides standard C++ utilities
#include "../src/storage/page.h"         // Provides Page and serialization functions
#include "../src/storage/disk_manager.h" // Provides DiskManager
#include "../src/storage/buffer_pool_manager.h" // Provides BufferPoolManager

using namespace std;


// Simulates a disk that allows reads but rejects every write
class FailingWriteDiskManager : public DiskManager {
public:
    // Reuse the original DiskManager constructor
    using DiskManager::DiskManager;

    // Simulate a failed disk write
    void writePage(uint32_t pageId, const char* data) override {
        throw runtime_error("Simulated disk write failure");
    }
};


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
    
    // Test 8: A failed disk read must not corrupt the buffer pool
    {
        // Open the temporary database containing valid pages
        DiskManager disk(testFile);

        // Create a pool that can hold only one page
        BufferPoolManager pool(1, disk);

        // Load page zero into the only available frame
        PageBuffer* originalPage = pool.fetchPage(0);

        if (originalPage == nullptr) {
            cerr << "FAIL: Could not load original page\n";
            return 1;
        }

        // Remember the original page contents
        Page originalContents;

        if (!deserializePage(*originalPage, originalContents)) {
            cerr << "FAIL: Could not deserialize original page\n";
            return 1;
        }

        // Request a page that does not exist on disk
        bool readFailed = false;

        try {
            pool.fetchPage(99);
        }
        catch (const runtime_error&) {
            // The expected disk read failure occurred
            readFailed = true;
        }

        // Confirm that the missing page really caused an error
        if (!readFailed) {
            cerr << "FAIL: Missing page did not cause a read error\n";
            return 1;
        }

        // The original page should still occupy the only frame
        if (pool.getUsedFrameCount() != 1) {
            cerr << "FAIL: Buffer pool state changed after failed read\n";
            return 1;
        }

        // Fetch the original page again
        PageBuffer* recoveredPage = pool.fetchPage(0);

        // It should return the same cached memory frame
        if (recoveredPage != originalPage) {
            cerr << "FAIL: Original page was lost after failed read\n";
            return 1;
        }

        // Verify that the original page contents are unchanged
        Page recoveredContents;

        if (!deserializePage(*recoveredPage, recoveredContents)) {
            cerr << "FAIL: Could not deserialize recovered page\n";
            return 1;
        }

        if (recoveredContents.header.recordCount !=
            originalContents.header.recordCount) {
            cerr << "FAIL: Original page contents were changed\n";
            return 1;
        }

        // Confirm that the original page is still accessible
        if (!recoveredContents.readRecord(0, record)) {
            cerr << "FAIL: Could not read recovered record\n";
            return 1;
        }

        // Test 7 previously saved this updated record to page zero
        if (record.id != 99 || string(record.name) != "UpdatedData") {
            cerr << "FAIL: Recovered page contains incorrect data\n";
            return 1;
        }
    }
    
    // Test 9: A failed disk write must not remove a dirty cached page
    {
        const string failureTestFile = "write_failure_test.db";

        // Prepare two valid pages using the normal disk manager
        {
            DiskManager normalDisk(failureTestFile);

            Page firstPage;
            firstPage.insertRecord(101, "DirtyPage");

            Page secondPage;
            secondPage.insertRecord(102, "NextPage");

            PageBuffer firstBuffer = serializePage(firstPage);
            PageBuffer secondBuffer = serializePage(secondPage);

            normalDisk.writePage(0, firstBuffer.data());
            normalDisk.writePage(1, secondBuffer.data());
        }

        // Use a disk manager that deliberately rejects writes
        FailingWriteDiskManager failingDisk(failureTestFile);

        // Create a pool with room for only one page
        BufferPoolManager pool(1, failingDisk);

        // Load page zero
        PageBuffer* originalPage = pool.fetchPage(0);

        if (originalPage == nullptr) {
            cerr << "FAIL: Could not load original page\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // Modify the cached page
        Page modifiedPage;
        modifiedPage.insertRecord(999, "UnsavedData");
        *originalPage = serializePage(modifiedPage);

        // Mark page zero as dirty
        if (!pool.markDirty(0)) {
            cerr << "FAIL: Could not mark original page dirty\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // Request page one, forcing eviction of page zero
        bool writeFailed = false;

        try {
            pool.fetchPage(1);
        }
        catch (const runtime_error&) {
            // The simulated write failure is expected
            writeFailed = true;
        }

        // Verify that the simulated write failure occurred
        if (!writeFailed) {
            cerr << "FAIL: Disk write failure was not triggered\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // The original page must still occupy the frame
        if (pool.getUsedFrameCount() != 1) {
            cerr << "FAIL: Buffer pool lost its occupied frame\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // The original page must still be cached
        PageBuffer* recoveredPage = pool.fetchPage(0);

        if (recoveredPage != originalPage) {
            cerr << "FAIL: Original page was lost after write failure\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // The page must still be marked dirty
        if (!pool.markDirty(0)) {
            cerr << "FAIL: Original page is no longer cached\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // Verify that the unsaved changes remain in memory
        Page recoveredContents;

        if (!deserializePage(*recoveredPage, recoveredContents)) {
            cerr << "FAIL: Could not deserialize recovered page\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        if (!recoveredContents.readRecord(0, record)) {
            cerr << "FAIL: Could not read recovered record\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        if (record.id != 999 || string(record.name) != "UnsavedData") {
            cerr << "FAIL: Dirty page contents were lost\n";
            remove(failureTestFile.c_str());
            return 1;
        }

        // Remove the isolated test database
        if (remove(failureTestFile.c_str()) != 0) {
            cerr << "WARNING: Could not remove write failure test file\n";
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
