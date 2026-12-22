#pragma once

#include <bits/stdc++.h>
#include "page.h"
#include "disk_manager.h"

using namespace std;

class WalManager;

struct BufferFrame {
    PageBuffer data{};
    uint32_t pageId = 0;
    bool isValid = false;
    bool isDirty = false;
    uint32_t pinCount = 0;
    uint64_t pageLsn = 0;
};

class BufferPoolManager {
public:
    BufferPoolManager(
        size_t poolSize,
        DiskManager& diskManager,
        WalManager* walManager = nullptr
    );

    // Fetch an existing page from the buffer pool or disk.
    PageBuffer* fetchPage(uint32_t pageId);

    // Create a new zero-filled page in the buffer pool.
    PageBuffer* createPage(uint32_t pageId);

    // Release one pin held by the caller.
    bool unpinPage(uint32_t pageId);

    // Mark a cached page as modified.
    bool markDirty(uint32_t pageId);

    // Associate the latest WAL record LSN with a cached page.
    bool setPageLsn(uint32_t pageId, uint64_t lsn);

    // Apply a complete page image to a currently pinned page.
    bool applyPageUpdate(
        uint32_t pageId,
        const PageBuffer& afterImage,
        uint64_t lsn
    );

    // Write one dirty cached page to disk.
    bool flushPage(uint32_t pageId);

    // Write every dirty page to disk.
    void flushAll();

    size_t getPoolSize() const;
    size_t getUsedFrameCount() const;

private:
    size_t poolSize;
    DiskManager& diskManager;
    WalManager* walManager;

    vector<BufferFrame> frames;
    unordered_map<uint32_t, size_t> pageTable;
    deque<uint32_t> fifoOrder;

    // Write a dirty frame while enforcing WAL-before-data ordering.
    bool writeFrame(BufferFrame& frame);
};
