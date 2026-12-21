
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

    PageBuffer* fetchPage(uint32_t pageId);
    bool unpinPage(uint32_t pageId);
    bool markDirty(uint32_t pageId);
    bool setPageLsn(uint32_t pageId, uint64_t lsn);

    // Apply a complete page image to a currently pinned page.
    // The page is changed only if all validation succeeds.
    bool applyPageUpdate(
        uint32_t pageId,
        const PageBuffer& afterImage,
        uint64_t lsn
    );

    bool flushPage(uint32_t pageId);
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

    bool writeFrame(BufferFrame& frame);
};
