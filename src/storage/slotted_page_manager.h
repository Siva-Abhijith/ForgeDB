
#pragma once

#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "buffer_pool_manager.h"
#include "slotted_page.h"
#include "transaction/transaction_manager.h"

// Connects SlottedPage objects to the existing buffer pool.
class SlottedPageManager {
private:
    BufferPoolManager& bufferPool;
    TransactionManager* transactionManager;

    void persistImage(
        uint32_t pageId,
        const PageBuffer& image,
        uint64_t transactionId = 0
    ) {
        if (transactionId != 0) {
            if (transactionManager == nullptr) {
                throw std::logic_error(
                    "An external transaction requires a TransactionManager"
                );
            }
            transactionManager->updatePage(
                transactionId, bufferPool, pageId, image
            );
            return;
        }

        if (transactionManager == nullptr) {
            PageBuffer* frame = bufferPool.fetchPage(pageId);
            if (frame == nullptr) {
                throw std::runtime_error("Could not fetch page for write");
            }
            *frame = image;
            const bool dirty = bufferPool.markDirty(pageId);
            const bool unpinned = bufferPool.unpinPage(pageId);
            if (!dirty || !unpinned) {
                throw std::runtime_error("Could not mark page dirty");
            }
            return;
        }

        auto transaction = transactionManager->beginTransaction();
        try {
            transactionManager->updatePage(
                transaction->getTransactionId(), bufferPool, pageId, image
            );
            transactionManager->commitTransaction(transaction->getTransactionId());
        } catch (...) {
            try {
                transactionManager->abortTransaction(transaction->getTransactionId());
            } catch (...) {
                // Preserve the original failure. Recovery will finish an
                // incomplete transaction if abort itself cannot complete.
            }
            throw;
        }
    }

public:
    explicit SlottedPageManager(
        BufferPoolManager& pool,
        TransactionManager* transactions = nullptr
    )
        : bufferPool(pool), transactionManager(transactions) {}

    // Creates an empty slotted page at an existing page ID.
    bool createPage(uint32_t pageId, uint64_t transactionId = 0) {
        SlottedPage page;
        return writePage(pageId, page, transactionId);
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
    bool writePage(
        uint32_t pageId,
        const SlottedPage& page,
        uint64_t transactionId = 0
    ) {
        if (!page.isValid()) {
            return false;
        }

        PageBuffer image{};
        SlottedPageBuffer bytes = page.serialize();
        std::memcpy(image.data(), bytes.data(), SLOTTED_PAGE_SIZE);

        try {
            persistImage(pageId, image, transactionId);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }

    // Inserts a record and persists the modified page.
    bool insertRecord(
        uint32_t pageId,
        const std::vector<uint8_t>& payload,
        uint32_t& slotId,
        uint64_t transactionId = 0
    ) {
        SlottedPage page;

        if (!readPage(pageId, page)) {
            return false;
        }

        if (!page.insertRecord(payload, slotId)) {
            return false;
        }

        return writePage(pageId, page, transactionId);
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
    bool deleteRecord(
        uint32_t pageId,
        uint32_t slotId,
        uint64_t transactionId = 0
    ) {
        SlottedPage page;

        if (!readPage(pageId, page)) {
            return false;
        }

        if (!page.deleteRecord(slotId)) {
            return false;
        }

        return writePage(pageId, page, transactionId);
    }

    // Flushes all dirty pages to disk.
    void flushAll() {
        bufferPool.flushAll();
    }
};
