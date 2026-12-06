
#include "buffer_pool_manager.h"  // Provides the class declaration

// Creates the requested number of empty frames
BufferPoolManager::BufferPoolManager(
    size_t poolSize,
    DiskManager& diskManager
)
    : poolSize(poolSize),
      diskManager(diskManager),
      frames(poolSize) {
}

// Fetches a page from memory or loads it from disk
PageBuffer* BufferPoolManager::fetchPage(uint32_t pageId) {

    // Return the existing frame if this page is already cached
    auto existing = pageTable.find(pageId);

    if (existing != pageTable.end()) {
        return &frames[existing->second].data;
    }

    // Find an unused frame first
    size_t frameIndex = frames.size();

    for (size_t i = 0; i < frames.size(); i++) {
        if (!frames[i].isValid) {
            frameIndex = i;
            break;
        }
    }

    // Check whether the pool is completely full
    bool needsEviction = (frameIndex == frames.size());

    // Store the victim information without removing it yet
    uint32_t victimPageId = 0;

    if (needsEviction) {

        // A zero-sized pool cannot hold any pages
        if (fifoOrder.empty()) {
            return nullptr;
        }

        // Identify the oldest cached page
        victimPageId = fifoOrder.front();

        // Find the frame containing that page
        auto victim = pageTable.find(victimPageId);

        if (victim == pageTable.end()) {
            throw runtime_error("FIFO queue and page table disagree");
        }

        frameIndex = victim->second;
    }

    // Load the requested page into temporary memory first
    // If this read fails, the existing cache remains unchanged
    PageBuffer loadedData{};
    diskManager.readPage(pageId, loadedData.data());

    // Only now is it safe to save and remove the victim
    if (needsEviction) {

        BufferFrame& victimFrame = frames[frameIndex];

        // Save the victim if it contains unsaved changes
        if (victimFrame.isDirty) {
            diskManager.writePage(
                victimFrame.pageId,
                victimFrame.data.data()
            );
        }

        // Remove the victim from the cache structures
        pageTable.erase(victimPageId);
        fifoOrder.pop_front();
    }

    // Store the newly loaded page in the selected frame
    BufferFrame& frame = frames[frameIndex];

    frame.data = loadedData;
    frame.pageId = pageId;
    frame.isValid = true;
    frame.isDirty = false;

    // Register the new page in the cache
    pageTable[pageId] = frameIndex;
    fifoOrder.push_back(pageId);

    // Return the newly loaded page
    return &frame.data;
}


// Marks a cached page as modified
bool BufferPoolManager::markDirty(uint32_t pageId) {

    // Find the frame holding the requested page
    auto found = pageTable.find(pageId);

    // A page that is not cached cannot be marked dirty
    if (found == pageTable.end()) {
        return false;
    }

    // Remember that this page must be saved before eviction
    frames[found->second].isDirty = true;

    return true;
}

// Returns the configured number of frames
size_t BufferPoolManager::getPoolSize() const {
    return poolSize;
}

// Counts the frames currently holding pages
size_t BufferPoolManager::getUsedFrameCount() const {
    size_t usedFrames = 0;

    // Count every occupied frame
    for (const BufferFrame& frame : frames) {
        if (frame.isValid) {
            usedFrames++;
        }
    }

    return usedFrames;
}

bool BufferPoolManager::flushPage(uint32_t pageId) {
    // Find the page in the buffer pool.
    auto found = pageTable.find(pageId);

    // A page that is not cached cannot be flushed.
    if (found == pageTable.end()) {
        return false;
    }

    // Get the frame containing the page.
    BufferFrame& frame = frames[found->second];

    // No disk write is needed if the page is already clean.
    if (!frame.isDirty) {
        return true;
    }

    // Write the page to disk.
    // If this throws an exception, the page remains dirty.
    diskManager.writePage(frame.pageId, frame.data.data());

    // Mark clean only after the write succeeds.
    frame.isDirty = false;

    return true;
}

void BufferPoolManager::flushAll() {
    // Visit every frame in the buffer pool.
    for (BufferFrame& frame : frames) {

        // Ignore unused frames and pages that are already clean.
        if (!frame.isValid || !frame.isDirty) {
            continue;
        }

        // Save the page to disk.
        // If this fails, the exception propagates and this page stays dirty.
        diskManager.writePage(frame.pageId, frame.data.data());

        // Mark clean only after a successful write.
        frame.isDirty = false;
    }
}