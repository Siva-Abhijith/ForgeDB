
#pragma once
#include <bits/stdc++.h>
#include "page.h"
#include "disk_manager.h"

using namespace std;

// One memory frame stores one database page.
struct BufferFrame {
    PageBuffer data{};
    uint32_t pageId = 0;
    bool isValid = false;
    bool isDirty = false;

    // Number of active users currently holding this page.
    uint32_t pinCount = 0;
};

class BufferPoolManager {
public:
    BufferPoolManager(size_t poolSize, DiskManager& diskManager);

    // Load a page or reuse its cached frame.
    // Returns nullptr if every frame is pinned.
    PageBuffer* fetchPage(uint32_t pageId);

    // Release one pin acquired through fetchPage().
    bool unpinPage(uint32_t pageId);

    // Mark a cached page as modified.
    bool markDirty(uint32_t pageId);

    // Write one cached page to disk.
    bool flushPage(uint32_t pageId);

    // Write every dirty cached page to disk.
    void flushAll();

    size_t getPoolSize() const;
    size_t getUsedFrameCount() const;

private:
    size_t poolSize;
    DiskManager& diskManager;

    vector<BufferFrame> frames;
    unordered_map<uint32_t, size_t> pageTable;

    // Pages remain in the order they entered the buffer pool.
    deque<uint32_t> fifoOrder;
};
