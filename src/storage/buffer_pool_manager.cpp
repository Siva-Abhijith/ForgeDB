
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

    // If every frame is occupied, evict the oldest page
    if (frameIndex == frames.size()) {

        // A zero-sized pool cannot hold any pages
        if (fifoOrder.empty()) {
            return nullptr;
        }

        // Identify the page that entered the pool first
        uint32_t victimPageId = fifoOrder.front();

        // Find the frame containing the oldest page
        auto victim = pageTable.find(victimPageId);

        if (victim == pageTable.end()) {
            throw runtime_error("FIFO queue and page table disagree");
        }

        frameIndex = victim->second;
        BufferFrame& victimFrame = frames[frameIndex];

        // Save changes before reusing a dirty frame
        if (victimFrame.isDirty) {
            diskManager.writePage(
                victimFrame.pageId,
                victimFrame.data.data()
            );
        }

        // Remove the old page from the cache structures
        pageTable.erase(victimPageId);
        fifoOrder.pop_front();
    }

    // Load the requested page into a temporary buffer first
    PageBuffer loadedData{};

    // If reading fails, avoid replacing the frame's existing contents
    diskManager.readPage(pageId, loadedData.data());

    // Store the loaded bytes in the selected frame
    BufferFrame& frame = frames[frameIndex];
    frame.data = loadedData;
    frame.pageId = pageId;
    frame.isValid = true;
    frame.isDirty = false;

    // Record the page's frame and its arrival order
    pageTable[pageId] = frameIndex;
    fifoOrder.push_back(pageId);

    // Return access to the cached page bytes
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
