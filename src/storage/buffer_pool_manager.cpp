#include "buffer_pool_manager.h"
#include "wal_manager.h"

// Create a buffer pool with an optional WAL manager.
BufferPoolManager::BufferPoolManager(
    size_t poolSize,
    DiskManager& diskManager,
    WalManager* walManager
)
    : poolSize(poolSize),
      diskManager(diskManager),
      walManager(walManager),
      frames(poolSize) {
}

// Fetch a page and pin it so the buffer pool cannot evict it.
PageBuffer* BufferPoolManager::fetchPage(uint32_t pageId) {
    auto cached = pageTable.find(pageId);

    if (cached != pageTable.end()) {
        BufferFrame& frame = frames[cached->second];

        if (frame.pinCount == numeric_limits<uint32_t>::max()) {
            throw runtime_error("Page pin count overflow");
        }

        frame.pinCount++;
        return &frame.data;
    }

    PageBuffer loadedData{};
    diskManager.readPage(pageId, loadedData.data());

    size_t frameIndex = poolSize;

    for (size_t i = 0; i < poolSize; i++) {
        if (!frames[i].isValid) {
            frameIndex = i;
            break;
        }
    }

    auto victimPosition = fifoOrder.end();

    if (frameIndex == poolSize) {
        for (auto it = fifoOrder.begin(); it != fifoOrder.end(); ++it) {
            auto entry = pageTable.find(*it);

            if (entry == pageTable.end()) {
                continue;
            }

            BufferFrame& candidate = frames[entry->second];

            if (candidate.pinCount == 0) {
                victimPosition = it;
                frameIndex = entry->second;
                break;
            }
        }

        if (frameIndex == poolSize) {
            return nullptr;
        }
    }

    BufferFrame& victim = frames[frameIndex];

    if (victim.isValid && victim.isDirty) {
        if (!writeFrame(victim)) {
            return nullptr;
        }
    }

    if (victim.isValid) {
        pageTable.erase(victim.pageId);
        fifoOrder.erase(victimPosition);
    }

    BufferFrame& frame = frames[frameIndex];

    frame.data = loadedData;
    frame.pageId = pageId;
    frame.isValid = true;
    frame.isDirty = false;
    frame.pinCount = 1;
    frame.pageLsn = 0;

    pageTable[pageId] = frameIndex;
    fifoOrder.push_back(pageId);

    return &frame.data;
}

// Create a new zero-filled page without reading it from disk.
PageBuffer* BufferPoolManager::createPage(uint32_t pageId) {
    if (pageTable.find(pageId) != pageTable.end()) {
        return nullptr;
    }

    size_t frameIndex = poolSize;

    // Prefer an unused frame.
    for (size_t i = 0; i < poolSize; i++) {
        if (!frames[i].isValid) {
            frameIndex = i;
            break;
        }
    }

    auto victimPosition = fifoOrder.end();

    // Otherwise find the oldest unpinned frame.
    if (frameIndex == poolSize) {
        for (auto it = fifoOrder.begin(); it != fifoOrder.end(); ++it) {
            auto entry = pageTable.find(*it);

            if (entry == pageTable.end()) {
                continue;
            }

            BufferFrame& candidate = frames[entry->second];

            if (candidate.pinCount == 0) {
                victimPosition = it;
                frameIndex = entry->second;
                break;
            }
        }

        if (frameIndex == poolSize) {
            return nullptr;
        }
    }

    BufferFrame& victim = frames[frameIndex];

    if (victim.isValid && victim.isDirty) {
        if (!writeFrame(victim)) {
            return nullptr;
        }
    }

    if (victim.isValid) {
        pageTable.erase(victim.pageId);
        fifoOrder.erase(victimPosition);
    }

    BufferFrame& frame = frames[frameIndex];

    frame.data = PageBuffer{};
    frame.pageId = pageId;
    frame.isValid = true;
    frame.isDirty = false;
    frame.pinCount = 1;
    frame.pageLsn = 0;

    pageTable[pageId] = frameIndex;
    fifoOrder.push_back(pageId);

    return &frame.data;
}

// Release one pin held by the caller.
bool BufferPoolManager::unpinPage(uint32_t pageId) {
    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    BufferFrame& frame = frames[it->second];

    if (frame.pinCount == 0) {
        return false;
    }

    frame.pinCount--;
    return true;
}

// Mark a cached page as modified.
bool BufferPoolManager::markDirty(uint32_t pageId) {
    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    frames[it->second].isDirty = true;
    return true;
}

// Associate the latest WAL record LSN with a cached page.
bool BufferPoolManager::setPageLsn(uint32_t pageId, uint64_t lsn) {
    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    BufferFrame& frame = frames[it->second];

    if (lsn < frame.pageLsn) {
        return false;
    }

    frame.pageLsn = lsn;
    return true;
}

// Apply a complete after-image to a pinned page.
bool BufferPoolManager::applyPageUpdate(
    uint32_t pageId,
    const PageBuffer& afterImage,
    uint64_t lsn
) {
    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    BufferFrame& frame = frames[it->second];

    if (frame.pinCount == 0) {
        return false;
    }

    if (lsn == 0 || lsn <= frame.pageLsn) {
        return false;
    }

    frame.data = afterImage;
    frame.pageLsn = lsn;
    frame.isDirty = true;

    return true;
}

// Write a dirty frame while enforcing WAL-before-data ordering.
bool BufferPoolManager::writeFrame(BufferFrame& frame) {
    if (!frame.isValid) {
        return false;
    }

    if (!frame.isDirty) {
        return true;
    }

    if (walManager != nullptr && frame.pageLsn > 0) {
        walManager->flushThrough(frame.pageLsn);
    }

    diskManager.writePage(
        frame.pageId,
        frame.data.data()
    );

    frame.isDirty = false;
    return true;
}

// Write one dirty cached page to disk.
bool BufferPoolManager::flushPage(uint32_t pageId) {
    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    return writeFrame(frames[it->second]);
}

// Write every dirty page to disk.
void BufferPoolManager::flushAll() {
    for (BufferFrame& frame : frames) {
        if (frame.isValid && frame.isDirty) {
            writeFrame(frame);
        }
    }
}

size_t BufferPoolManager::getPoolSize() const {
    return poolSize;
}

size_t BufferPoolManager::getUsedFrameCount() const {
    size_t count = 0;

    for (const BufferFrame& frame : frames) {
        if (frame.isValid) {
            count++;
        }
    }

    return count;
}
