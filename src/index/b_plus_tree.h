#pragma once

#include <bits/stdc++.h>
#include "index/index_page.h"
#include "index/index_metadata_manager.h"
#include "storage/page_allocator.h"
#include "storage/buffer_pool_manager.h"
#include "transaction/transaction_manager.h"

using namespace std;

// A persistent B+ tree.
// Keys are int64_t and values are uint64_t packed record locations.
template <typename Key = int64_t, typename Value = uint64_t>
class BPlusTree {
private:
    static_assert(
        is_same<Key, int64_t>::value,
        "Persistent BPlusTree requires int64_t keys"
    );

    static_assert(
        is_same<Value, uint64_t>::value,
        "Persistent BPlusTree requires uint64_t values"
    );

    PageAllocator& pageAllocator;
    BufferPoolManager& bufferPool;

    IndexMetadataManager metadataManager;
    IndexMetadata metadata;

    // Optional WAL-backed transaction support. Legacy constructors leave this null.
    TransactionManager* transactionManager = nullptr;
    uint64_t activeTransactionId = 0;

    uint32_t rootPageId = INVALID_PAGE_ID;

    // Reads an index page through the buffer pool.
    IndexPage readPage(uint32_t pageId) const {
        PageBuffer* buffer = bufferPool.fetchPage(pageId);

        if (buffer == nullptr) {
            throw runtime_error("Buffer pool is full while reading index page");
        }

        IndexPage page;
        bool valid = false;

        try {
            valid = deserializeIndexPage(*buffer, page);

            if (!bufferPool.unpinPage(pageId)) {
                throw runtime_error("Could not unpin index page");
            }
        }
        catch (...) {
            bufferPool.unpinPage(pageId);
            throw;
        }

        if (!valid || page.header.pageId != pageId) {
            throw runtime_error("Invalid persistent index page");
        }

        return page;
    }

    // Writes an index page. During a transaction, the complete page image is
    // recorded in the WAL before it is installed in the buffer pool.
    void writePage(const IndexPage& page) {
        if (page.header.pageId == INVALID_PAGE_ID) {
            throw runtime_error("Cannot write index page without page ID");
        }

        PageBuffer serialized = serializeIndexPage(page);

        if (transactionManager != nullptr && activeTransactionId != 0) {
            transactionManager->updatePage(
                activeTransactionId,
                bufferPool,
                page.header.pageId,
                serialized
            );
            return;
        }

        // Compatibility path for trees created with the legacy constructor.
        PageBuffer* buffer = bufferPool.fetchPage(page.header.pageId);
        if (buffer == nullptr) {
            throw runtime_error("Buffer pool is full while writing index page");
        }

        try {
            *buffer = serialized;
            if (!bufferPool.markDirty(page.header.pageId)) {
                throw runtime_error("Could not mark index page dirty");
            }
            if (!bufferPool.unpinPage(page.header.pageId)) {
                throw runtime_error("Could not unpin index page");
            }
        }
        catch (...) {
            bufferPool.unpinPage(page.header.pageId);
            throw;
        }
    }

    // Persist a root change through the same WAL transaction as the page split.
    void updateMetadataRoot(uint32_t newRootPageId) {
        if (transactionManager != nullptr && activeTransactionId != 0) {
            IndexMetadata updated = metadata;
            updated.rootPageId = newRootPageId;
            PageBuffer serialized = serializeIndexMetadata(updated);
            transactionManager->updatePage(
                activeTransactionId,
                bufferPool,
                metadata.pageId,
                serialized
            );
            metadata = updated;
        }
        else {
            metadataManager.updateRoot(metadata, newRootPageId);
        }
    }

    template <typename Operation>
    auto runWriteTransaction(Operation&& operation) -> decltype(operation()) {
        if (transactionManager == nullptr) {
            return operation();
        }

        if (activeTransactionId != 0) {
            throw runtime_error("Nested B+ tree write transaction is not supported");
        }

        auto transaction = transactionManager->beginTransaction();
        const uint64_t transactionId = transaction->getTransactionId();
        const uint32_t originalRootPageId = rootPageId;
        const IndexMetadata originalMetadata = metadata;
        activeTransactionId = transactionId;

        try {
            auto result = operation();
            activeTransactionId = 0;
            transactionManager->commitTransaction(transactionId);
            return result;
        }
        catch (...) {
            activeTransactionId = 0;
            rootPageId = originalRootPageId;
            metadata = originalMetadata;
            try {
                transactionManager->abortTransaction(transactionId);
            }
            catch (...) {
                // Preserve the original operation failure. Recovery will process
                // any transaction whose abort could not be completed.
            }
            throw;
        }
    }

    // Allocates and initializes a new index page.
    uint32_t allocateIndexPage(IndexPageType type) {
        uint32_t pageId = pageAllocator.allocatePage();

        // A newly reserved page is zero-filled on disk. Create it in the
        // buffer pool so transactional initialization never needs a disk read.
        PageBuffer* newPage = bufferPool.createPage(pageId);
        if (newPage == nullptr) {
            throw runtime_error("Could not create index page in buffer pool");
        }

        IndexPage page;
        page.header.pageId = pageId;
        page.header.parentPageId = INVALID_PAGE_ID;
        page.header.keyCount = 0;
        page.header.nextLeafPageId = INVALID_PAGE_ID;
        page.header.type = type;

        try {
            writePage(page);
            if (!bufferPool.unpinPage(pageId)) {
                throw runtime_error("Could not release newly allocated index page");
            }
        }
        catch (...) {
            bufferPool.unpinPage(pageId);
            throw;
        }

        return pageId;
    }

    // Finds the leaf page that should contain a key.
    uint32_t findLeafPage(const Key& key) const {
        uint32_t currentPageId = rootPageId;

        while (true) {
            IndexPage page = readPage(currentPageId);

            if (page.header.type == IndexPageType::LEAF) {
                return currentPageId;
            }

            uint32_t childIndex = 0;

            // Separators represent the first key in each right subtree.
            while (childIndex < page.header.keyCount &&
                   key >= page.internalEntries[childIndex].key) {
                childIndex++;
            }

            currentPageId = page.childPageIds[childIndex];

            if (currentPageId == INVALID_PAGE_ID) {
                throw runtime_error("Invalid child page ID in B+ tree");
            }
        }
    }

    // Inserts a separator and a right child into an internal parent.
    void insertIntoParent(
        uint32_t leftPageId,
        Key separator,
        uint32_t rightPageId
    ) {
        IndexPage leftPage = readPage(leftPageId);
        uint32_t parentPageId = leftPage.header.parentPageId;

        // Splitting the root requires a new root.
        if (parentPageId == INVALID_PAGE_ID) {
            uint32_t newRootPageId =
                allocateIndexPage(IndexPageType::INTERNAL);

            IndexPage newRoot = readPage(newRootPageId);

            newRoot.header.keyCount = 1;
            newRoot.internalEntries[0].key = separator;
            newRoot.childPageIds[0] = leftPageId;
            newRoot.childPageIds[1] = rightPageId;

            leftPage.header.parentPageId = newRootPageId;

            IndexPage rightPage = readPage(rightPageId);
            rightPage.header.parentPageId = newRootPageId;

            writePage(leftPage);
            writePage(rightPage);
            writePage(newRoot);

            rootPageId = newRootPageId;
            updateMetadataRoot(rootPageId);

            return;
        }

        IndexPage parent = readPage(parentPageId);

        if (parent.header.type != IndexPageType::INTERNAL) {
            throw runtime_error("B+ tree parent is not an internal page");
        }

        uint32_t childIndex = 0;

        // Locate the left child in the parent.
        while (childIndex <= parent.header.keyCount &&
               parent.childPageIds[childIndex] != leftPageId) {
            childIndex++;
        }

        if (childIndex > parent.header.keyCount) {
            throw runtime_error("Could not locate child in B+ tree parent");
        }

        // Use temporary vectors because insertion may exceed page capacity.
        vector<Key> keys;
        vector<uint32_t> children;

        for (uint32_t i = 0; i < parent.header.keyCount; i++) {
            keys.push_back(parent.internalEntries[i].key);
        }

        for (uint32_t i = 0; i <= parent.header.keyCount; i++) {
            children.push_back(parent.childPageIds[i]);
        }

        keys.insert(keys.begin() + childIndex, separator);
        children.insert(children.begin() + childIndex + 1, rightPageId);

        IndexPage rightPage = readPage(rightPageId);
        rightPage.header.parentPageId = parentPageId;
        writePage(rightPage);

        if (keys.size() <= INDEX_PAGE_MAX_KEYS) {
            parent.header.keyCount = static_cast<uint32_t>(keys.size());

            for (size_t i = 0; i < keys.size(); i++) {
                parent.internalEntries[i].key = keys[i];
            }

            for (size_t i = 0; i < children.size(); i++) {
                parent.childPageIds[i] = children[i];
            }

            writePage(parent);
            return;
        }

        // An overflowing internal page must be split.
        splitInternal(parent, keys, children);
    }

    // Splits an internal page and promotes its middle separator.
    void splitInternal(
        IndexPage& leftPage,
        const vector<Key>& keys,
        const vector<uint32_t>& children
    ) {
        size_t middle = keys.size() / 2;
        Key promotedKey = keys[middle];

        uint32_t rightPageId =
            allocateIndexPage(IndexPageType::INTERNAL);

        IndexPage rightPage = readPage(rightPageId);

        rightPage.header.parentPageId =
            leftPage.header.parentPageId;

        // The promoted key is removed from both resulting pages.
        leftPage.header.keyCount = static_cast<uint32_t>(middle);

        for (size_t i = 0; i < middle; i++) {
            leftPage.internalEntries[i].key = keys[i];
        }

        for (size_t i = 0; i <= middle; i++) {
            leftPage.childPageIds[i] = children[i];
        }

        size_t rightKeyCount = keys.size() - middle - 1;

        rightPage.header.keyCount =
            static_cast<uint32_t>(rightKeyCount);

        for (size_t i = 0; i < rightKeyCount; i++) {
            rightPage.internalEntries[i].key =
                keys[middle + 1 + i];
        }

        for (size_t i = 0; i <= rightKeyCount; i++) {
            rightPage.childPageIds[i] =
                children[middle + 1 + i];
        }

        // Update the parent reference of every moved child.
        for (size_t i = 0; i <= middle; i++) {
            IndexPage child = readPage(children[i]);
            child.header.parentPageId = leftPage.header.pageId;
            writePage(child);
        }

        for (size_t i = 0; i <= rightKeyCount; i++) {
            IndexPage child = readPage(children[middle + 1 + i]);
            child.header.parentPageId = rightPageId;
            writePage(child);
        }

        writePage(leftPage);
        writePage(rightPage);

        insertIntoParent(
            leftPage.header.pageId,
            promotedKey,
            rightPageId
        );
    }

    bool insertImpl(const Key& key, const Value& value) {
        uint32_t leafPageId = findLeafPage(key);
        IndexPage leaf = readPage(leafPageId);

        // Find the sorted insertion position.
        size_t position = 0;

        while (position < leaf.header.keyCount &&
               leaf.leafEntries[position].key < key) {
            position++;
        }

        // Reject duplicate keys.
        if (position < leaf.header.keyCount &&
            leaf.leafEntries[position].key == key) {
            return false;
        }

        // Build a temporary list to handle an overflowing leaf.
        vector<IndexLeafEntry> entries;

        for (uint32_t i = 0; i < leaf.header.keyCount; i++) {
            entries.push_back(leaf.leafEntries[i]);
        }

        entries.insert(
            entries.begin() + position,
            IndexLeafEntry{key, value}
        );

        if (entries.size() <= INDEX_PAGE_MAX_KEYS) {
            leaf.header.keyCount =
                static_cast<uint32_t>(entries.size());

            for (size_t i = 0; i < entries.size(); i++) {
                leaf.leafEntries[i] = entries[i];
            }

            writePage(leaf);
        }
        else {
            // Split the overflow entries without serializing an oversized page.
            splitOverflowLeaf(leaf, entries);
        }

        return true;
    }

    bool eraseImpl(const Key& key) {
        // Find the leaf that should contain the key.
        uint32_t leafPageId = findLeafPage(key);
        IndexPage leaf = readPage(leafPageId);

        size_t position = 0;
        while (position < leaf.header.keyCount &&
               leaf.leafEntries[position].key < key) {
            position++;
        }

        if (position == leaf.header.keyCount ||
            leaf.leafEntries[position].key != key) {
            return false;
        }

        for (size_t i = position; i + 1 < leaf.header.keyCount; i++) {
            leaf.leafEntries[i] = leaf.leafEntries[i + 1];
        }

        leaf.header.keyCount--;
        writePage(leaf);
        return true;
    }

    template <typename Operation>
    auto runInExternalTransaction(
        uint64_t transactionId,
        Operation&& operation
    ) -> decltype(operation()) {
        if (transactionManager == nullptr || transactionId == 0) {
            throw logic_error(
                "External B+ tree transactions require a TransactionManager and active transaction ID"
            );
        }
        if (activeTransactionId != 0) {
            throw logic_error("B+ tree already has an active write transaction");
        }

        const uint32_t originalRootPageId = rootPageId;
        const IndexMetadata originalMetadata = metadata;
        activeTransactionId = transactionId;
        try {
            auto result = operation();
            activeTransactionId = 0;
            return result;
        } catch (...) {
            activeTransactionId = 0;
            rootPageId = originalRootPageId;
            metadata = originalMetadata;
            throw;
        }
    }

public:
    // Creates a new tree or reopens an existing tree using its metadata page.
    BPlusTree(
        PageAllocator& allocator,
        BufferPoolManager& pool,
        uint32_t indexId,
        uint32_t metadataPageId = INVALID_PAGE_ID
    )
        : pageAllocator(allocator),
          bufferPool(pool),
          metadataManager(allocator, pool) {

        if (metadataPageId == INVALID_PAGE_ID) {
            // Create the first empty leaf page.
            rootPageId = allocateIndexPage(IndexPageType::LEAF);

            // Save the root page ID in persistent metadata.
            metadata = metadataManager.createMetadata(
                indexId,
                rootPageId
            );
        }
        else {
            // Recover the existing root page ID.
            if (!metadataManager.loadMetadata(
                    metadataPageId,
                    metadata)) {
                throw runtime_error("Could not load B+ tree metadata");
            }

            if (metadata.indexId != indexId) {
                throw runtime_error("B+ tree index ID mismatch");
            }

            rootPageId = metadata.rootPageId;

            // Validate that the root page exists and is readable.
            IndexPage root = readPage(rootPageId);

            if (root.header.parentPageId != INVALID_PAGE_ID) {
                throw runtime_error("Recovered B+ tree root has a parent");
            }
        }
    }

    // WAL-backed constructor. The TransactionManager must share the database's
    // WalManager and the buffer pool must have that same WAL manager attached.
    BPlusTree(
        PageAllocator& allocator,
        BufferPoolManager& pool,
        TransactionManager& transactions,
        uint32_t indexId,
        uint32_t metadataPageId = INVALID_PAGE_ID
    )
        : pageAllocator(allocator),
          bufferPool(pool),
          metadataManager(allocator, pool),
          transactionManager(&transactions) {

        if (metadataPageId == INVALID_PAGE_ID) {
            // Initial tree creation is bootstrap work. Subsequent mutations,
            // including root changes, are WAL-backed.
            rootPageId = allocateIndexPage(IndexPageType::LEAF);
            metadata = metadataManager.createMetadata(indexId, rootPageId);
        }
        else {
            if (!metadataManager.loadMetadata(metadataPageId, metadata)) {
                throw runtime_error("Could not load B+ tree metadata");
            }
            if (metadata.indexId != indexId) {
                throw runtime_error("B+ tree index ID mismatch");
            }
            rootPageId = metadata.rootPageId;
            IndexPage root = readPage(rootPageId);
            if (root.header.parentPageId != INVALID_PAGE_ID) {
                throw runtime_error("Recovered B+ tree root has a parent");
            }
        }
    }

    // Prevent accidental shallow copies.
    BPlusTree(const BPlusTree&) = delete;
    BPlusTree& operator=(const BPlusTree&) = delete;

    // Inserts a key in its own transaction for standalone callers.
    bool insert(const Key& key, const Value& value) {
        return runWriteTransaction([&]() {
            return insertImpl(key, value);
        });
    }

    // Adds an index entry to a transaction owned by the caller.
    bool insertInTransaction(
        const Key& key,
        const Value& value,
        uint64_t transactionId
    ) {
        return runInExternalTransaction(transactionId, [&]() {
            return insertImpl(key, value);
        });
    }

    // Splits a leaf containing one entry more than its page capacity.
    void splitOverflowLeaf(
        IndexPage& leaf,
        const vector<IndexLeafEntry>& entries
    ) {
        uint32_t rightPageId =
            allocateIndexPage(IndexPageType::LEAF);

        IndexPage rightPage = readPage(rightPageId);

        size_t middle = (entries.size() + 1) / 2;

        leaf.header.keyCount = static_cast<uint32_t>(middle);
        rightPage.header.keyCount =
            static_cast<uint32_t>(entries.size() - middle);

        rightPage.header.parentPageId =
            leaf.header.parentPageId;

        for (size_t i = 0; i < middle; i++) {
            leaf.leafEntries[i] = entries[i];
        }

        for (size_t i = middle; i < entries.size(); i++) {
            rightPage.leafEntries[i - middle] = entries[i];
        }

        // Preserve linked leaf traversal.
        rightPage.header.nextLeafPageId =
            leaf.header.nextLeafPageId;

        leaf.header.nextLeafPageId = rightPageId;

        Key separator = rightPage.leafEntries[0].key;

        writePage(leaf);
        writePage(rightPage);

        insertIntoParent(
            leaf.header.pageId,
            separator,
            rightPageId
        );
    }

    // Deletes a key in its own transaction for standalone callers.
    bool erase(const Key& key) {
        return runWriteTransaction([&]() {
            return eraseImpl(key);
        });
    }

    // Removes an index entry from a transaction owned by the caller.
    bool eraseInTransaction(
        const Key& key,
        uint64_t transactionId
    ) {
        return runInExternalTransaction(transactionId, [&]() {
            return eraseImpl(key);
        });
    }

    // Searches for a key and returns its packed 64-bit record location.
    bool search(const Key& key, Value& result) const {
        uint32_t leafPageId = findLeafPage(key);
        IndexPage leaf = readPage(leafPageId);

        size_t position = 0;

        while (position < leaf.header.keyCount &&
               leaf.leafEntries[position].key < key) {
            position++;
        }

        if (position == leaf.header.keyCount ||
            leaf.leafEntries[position].key != key) {
            return false;
        }

        result = leaf.leafEntries[position].recordLocation;
        return true;
    }

    // Prints all keys in sorted order using linked leaf pages.
    void printAll() const {
        uint32_t currentPageId = rootPageId;

        // Find the leftmost leaf.
        while (true) {
            IndexPage page = readPage(currentPageId);

            if (page.header.type == IndexPageType::LEAF) {
                break;
            }

            currentPageId = page.childPageIds[0];
        }

        // Traverse the linked leaves.
        while (currentPageId != INVALID_PAGE_ID) {
            IndexPage leaf = readPage(currentPageId);

            for (uint32_t i = 0; i < leaf.header.keyCount; i++) {
                cout << leaf.leafEntries[i].key << ' ';
            }

            currentPageId = leaf.header.nextLeafPageId;
        }

        cout << '\n';
    }

    // Returns the root page ID.
    uint32_t getRootPageId() const {
        return rootPageId;
    }

    // Returns the metadata page ID needed to reopen this tree.
    uint32_t getMetadataPageId() const {
        return metadata.pageId;
    }

    // Flushes any remaining dirty pages.
    void flush() {
        bufferPool.flushAll();
    }
};