
#pragma once  // Prevents duplicate header inclusion

#include <bits/stdc++.h>  // Provides containers and utilities
#include "page.h"  // Provides page definitions and PageBuffer
#include "disk_manager.h"  // Provides disk read/write operations

using namespace std;

// Represents one page-sized memory slot
struct BufferFrame {
    PageBuffer data{};  // Stores the bytes of one database page
    uint32_t pageId = 0;  // Identifies the page in this frame
    bool isValid = false;  // True when the frame contains a page
    bool isDirty = false;  // True when the page has unsaved changes
};

// Caches database pages and evicts them using FIFO
class BufferPoolManager {
public:
    // Creates a pool with a fixed number of frames
    BufferPoolManager(size_t poolSize, DiskManager& diskManager);

    // Returns a cached page or loads it from disk
    PageBuffer* fetchPage(uint32_t pageId);

    // Marks a cached page as modified
    bool markDirty(uint32_t pageId);

    // Save one cached page to disk.
    // Returns false if the page is not currently cached.
    // Returns true if it is already clean or was saved successfully.
    bool flushPage(uint32_t pageId);

    // Save every dirty page currently held in the buffer pool.
    void flushAll();

    // Returns the configured number of frames
    size_t getPoolSize() const;

    // Returns the number of frames currently in use
    size_t getUsedFrameCount() const;

private:
    size_t poolSize;  // Maximum number of pages held in memory
    DiskManager& diskManager;  // Handles page reads and writes
    vector<BufferFrame> frames;  // The actual memory frames
    unordered_map<uint32_t, size_t> pageTable;  // Maps page IDs to frame indexes
    deque<uint32_t> fifoOrder;  // Tracks pages from oldest to newest
};
