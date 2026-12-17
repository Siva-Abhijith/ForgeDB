
#include "buffer_pool_manager.h"

// Create a buffer pool with the requested number of frames.
BufferPoolManager::BufferPoolManager(
    size_t poolSize,
    DiskManager& diskManager
)
    : poolSize(poolSize),
      diskManager(diskManager),
      frames(poolSize) {
}

// Fetch a page and pin it so the buffer pool cannot evict it.
PageBuffer* BufferPoolManager::fetchPage(uint32_t pageId) {

    // Reuse an existing cached page.
    auto cached = pageTable.find(pageId);

    if (cached != pageTable.end()) {
        BufferFrame& frame = frames[cached->second];

        // Prevent the pin counter from wrapping around.
        if (frame.pinCount == numeric_limits<uint32_t>::max()) {
            throw runtime_error("Page pin count overflow");
        }

        frame.pinCount++;
        return &frame.data;
    }

    // Read the requested page before changing the current cache.
    // This protects existing cached pages if the disk read fails.
    PageBuffer loadedData{};
    diskManager.readPage(pageId, loadedData.data());

    // Find an unused frame first.
    size_t frameIndex = poolSize;

    for (size_t i = 0; i < poolSize; i++) {
        if (!frames[i].isValid) {
            frameIndex = i;
            break;
        }
    }

    // If no unused frame exists, find the oldest unpinned page.
    auto victimPosition = fifoOrder.end();

    if (frameIndex == poolSize) {
        for (auto it = fifoOrder.begin(); it != fifoOrder.end(); ++it) {
            auto entry = pageTable.find(*it);

            // Ignore stale queue entries defensively.
            if (entry == pageTable.end()) {
                continue;
            }

            BufferFrame& candidate = frames[entry->second];

            // Pinned pages are not eligible for eviction.
            if (candidate.pinCount == 0) {
                victimPosition = it;
                frameIndex = entry->second;
                break;
            }
        }

        // Every frame is currently pinned.
        if (frameIndex == poolSize) {
            return nullptr;
        }
    }

    // Save a dirty victim before replacing it.
    if (frames[frameIndex].isValid &&
        frames[frameIndex].isDirty) {

        diskManager.writePage(
            frames[frameIndex].pageId,
            frames[frameIndex].data.data()
        );
    }

    // Remove the victim only after its write succeeds.
    if (frames[frameIndex].isValid) {
        uint32_t victimPageId = frames[frameIndex].pageId;

        pageTable.erase(victimPageId);

        // Remove the selected FIFO entry.
        fifoOrder.erase(victimPosition);
    }

    // Install the newly loaded page in the available frame.
    BufferFrame& frame = frames[frameIndex];

    frame.data = loadedData;
    frame.pageId = pageId;
    frame.isValid = true;
    frame.isDirty = false;

    // fetchPage returns a pinned page.
    frame.pinCount = 1;

    pageTable[pageId] = frameIndex;
    fifoOrder.push_back(pageId);

    return &frame.data;
}

// Release one pin held by the caller.
bool BufferPoolManager::unpinPage(uint32_t pageId) {

    auto it = pageTable.find(pageId);

    // The page is not currently cached.
    if (it == pageTable.end()) {
        return false;
    }

    BufferFrame& frame = frames[it->second];

    // Prevent pin count underflow.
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

// Write one dirty cached page to disk.
bool BufferPoolManager::flushPage(uint32_t pageId) {

    auto it = pageTable.find(pageId);

    if (it == pageTable.end()) {
        return false;
    }

    BufferFrame& frame = frames[it->second];

    if (!frame.isDirty) {
        return true;
    }

    // Clear the dirty flag only after the write succeeds.
    diskManager.writePage(pageId, frame.data.data());

    frame.isDirty = false;
    return true;
}

// Write every dirty page to disk.
void BufferPoolManager::flushAll() {

    for (BufferFrame& frame : frames) {

        if (!frame.isValid || !frame.isDirty) {
            continue;
        }

        // If a write fails, the current page remains dirty.
        diskManager.writePage(frame.pageId, frame.data.data());

        frame.isDirty = false;
    }
}

// Return the configured number of frames.
size_t BufferPoolManager::getPoolSize() const {
    return poolSize;
}

// Return the number of occupied frames.
size_t BufferPoolManager::getUsedFrameCount() const {
    size_t count = 0;

    for (const BufferFrame& frame : frames) {
        if (frame.isValid) {
            count++;
        }
    }

    return count;
}
