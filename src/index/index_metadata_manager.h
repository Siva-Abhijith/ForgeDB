
#pragma once

#include <bits/stdc++.h>
#include "index_metadata.h"
#include "storage/page_allocator.h"
#include "storage/buffer_pool_manager.h"

using namespace std;

// Manages persistent B+ tree metadata pages.
class IndexMetadataManager {
private:
    PageAllocator& pageAllocator;
    BufferPoolManager& bufferPool;

public:
    // Both components must refer to the same database.
    IndexMetadataManager(
        PageAllocator& allocator,
        BufferPoolManager& pool
    )
        : pageAllocator(allocator),
          bufferPool(pool) {
    }

    // Allocates and initializes metadata for a new index.
    IndexMetadata createMetadata(
        uint32_t indexId,
        uint32_t rootPageId
    ) {
        if (rootPageId == INVALID_PAGE_ID) {
            throw runtime_error("Cannot create metadata without a root page");
        }

        // Reserve a unique metadata page.
        uint32_t metadataPageId = pageAllocator.allocatePage();

        IndexMetadata metadata;
        metadata.pageId = metadataPageId;
        metadata.rootPageId = rootPageId;
        metadata.indexId = indexId;

        // Fetch the reserved page into the buffer pool.
        PageBuffer* buffer = bufferPool.fetchPage(metadataPageId);

        if (buffer == nullptr) {
            throw runtime_error("Buffer pool is full while creating metadata");
        }

        try {
            // Serialize metadata into the pinned page.
            *buffer = serializeIndexMetadata(metadata);

            // Mark the page dirty so it will be persisted.
            if (!bufferPool.markDirty(metadataPageId)) {
                throw runtime_error("Could not mark metadata page dirty");
            }

            // Persist the new metadata page.
            if (!bufferPool.flushPage(metadataPageId)) {
                throw runtime_error("Could not flush metadata page");
            }

            // Release the page pin.
            if (!bufferPool.unpinPage(metadataPageId)) {
                throw runtime_error("Could not unpin metadata page");
            }
        }
        catch (...) {
            // Avoid leaking a pin when an operation fails.
            bufferPool.unpinPage(metadataPageId);
            throw;
        }

        return metadata;
    }

    // Loads and validates metadata from its page ID.
    bool loadMetadata(
        uint32_t metadataPageId,
        IndexMetadata& result
    ) {
        PageBuffer* buffer = bufferPool.fetchPage(metadataPageId);

        if (buffer == nullptr) {
            throw runtime_error("Buffer pool is full while loading metadata");
        }

        bool success = false;

        try {
            IndexMetadata loaded;

            success = deserializeIndexMetadata(*buffer, loaded);

            if (success && loaded.pageId == metadataPageId) {
                result = loaded;
            }
            else {
                success = false;
            }

            if (!bufferPool.unpinPage(metadataPageId)) {
                throw runtime_error("Could not unpin metadata page");
            }
        }
        catch (...) {
            bufferPool.unpinPage(metadataPageId);
            throw;
        }

        return success;
    }

    // Updates the root page ID after a root split.
    void updateRoot(
        IndexMetadata& metadata,
        uint32_t newRootPageId
    ) {
        if (newRootPageId == INVALID_PAGE_ID) {
            throw runtime_error("Invalid new B+ tree root page ID");
        }

        PageBuffer* buffer = bufferPool.fetchPage(metadata.pageId);

        if (buffer == nullptr) {
            throw runtime_error("Buffer pool is full while updating metadata");
        }

        try {
            // Update the in-memory metadata first.
            metadata.rootPageId = newRootPageId;

            // Serialize the updated metadata into the page.
            *buffer = serializeIndexMetadata(metadata);

            if (!bufferPool.markDirty(metadata.pageId)) {
                throw runtime_error("Could not mark metadata page dirty");
            }

            // Persist the updated root page ID.
            if (!bufferPool.flushPage(metadata.pageId)) {
                throw runtime_error("Could not flush updated metadata");
            }

            if (!bufferPool.unpinPage(metadata.pageId)) {
                throw runtime_error("Could not unpin metadata page");
            }
        }
        catch (...) {
            bufferPool.unpinPage(metadata.pageId);
            throw;
        }
    }
};
