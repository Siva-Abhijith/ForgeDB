
#pragma once

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "buffer_pool_manager.h"
#include "slotted_page.h"

// Connects SlottedPage objects to the existing buffer pool.
class SlottedPageManager {
private:
    BufferPoolManager& bufferPool;

public:
    explicit SlottedPageManager(BufferPoolManager& pool)
        : bufferPool(pool) {}

    // Creates an empty slotted page at an existing page ID.
    bool createPage(uint32_t pageId) {
        SlottedPage page;
        return writePage(pageId, page);
    }

    // Reads and validates a slotted page from the buffer pool.
    bool readPage(uint32_t pageId, SlottedPage& page) {
        PageBuffer* frame = bufferPool.fetchPage(pageId);

        if (frame == nullptr) {
            return false;
        }

        // Copy the cached bytes into the slotted-page format.
        SlottedPageBuffer bytes{};

        std::memcpy(
            bytes.data(),
            frame->data(),
            SLOTTED_PAGE_SIZE
        );

        bool valid = page.deserialize(bytes);

        // Release the pin even if the page is invalid.
        bufferPool.unpinPage(pageId);

        return valid;
    }

    // Writes a validated slotted page into the buffer pool.
    bool writePage(uint32_t pageId, const SlottedPage& page) {
        if (!page.isValid()) {
            return false;
        }

        PageBuffer* frame = bufferPool.fetchPage(pageId);

        if (frame == nullptr) {
            return false;
        }

        SlottedPageBuffer bytes = page.serialize();

        // Copy the slotted-page bytes into the cached frame.
        std::memcpy(
            frame->data(),
            bytes.data(),
            SLOTTED_PAGE_SIZE
        );

        bool dirty = bufferPool.markDirty(pageId);
        bool unpinned = bufferPool.unpinPage(pageId);

        return dirty && unpinned;
    }

    // Inserts a record and persists the modified page.
    bool insertRecord(
        uint32_t pageId,
        const std::vector<uint8_t>& payload,
        uint32_t& slotId
    ) {
        SlottedPage page;

        if (!readPage(pageId, page)) {
            return false;
        }

        if (!page.insertRecord(payload, slotId)) {
            return false;
        }

        return writePage(pageId, page);
    }

    // Reads one record by its stable slot ID.
    bool readRecord(
        uint32_t pageId,
        uint32_t slotId,
        std::vector<uint8_t>& payload
    ) {
        SlottedPage page;

        if (!readPage(pageId, page)) {
            return false;
        }

        return page.readRecord(slotId, payload);
    }

    // Deletes a record and persists compaction.
    bool deleteRecord(uint32_t pageId, uint32_t slotId) {
        SlottedPage page;

        if (!readPage(pageId, page)) {
            return false;
        }

        if (!page.deleteRecord(slotId)) {
            return false;
        }

        return writePage(pageId, page);
    }

    // Flushes all dirty pages to disk.
    void flushAll() {
        bufferPool.flushAll();
    }
};
