
#pragma once

#include <bits/stdc++.h>
#include "storage/page.h"

using namespace std;

// Identifies the type of an index page.
enum class IndexPageType : uint32_t {
    LEAF = 1,
    INTERNAL = 2
};

// Special value representing a page that does not exist.
static constexpr uint32_t INVALID_PAGE_ID = UINT32_MAX;

// Identifies ForgeDB index pages on disk.
static constexpr uint32_t INDEX_PAGE_MAGIC = 0x46474442;

// Version 2 uses signed 64-bit index keys.
static constexpr uint32_t INDEX_PAGE_VERSION = 2;

// Maximum number of keys stored in one index page.
static constexpr uint32_t INDEX_PAGE_MAX_KEYS = 100;

// Stores metadata common to every index page.
struct IndexPageHeader {
    uint32_t pageId = INVALID_PAGE_ID;
    uint32_t parentPageId = INVALID_PAGE_ID;
    uint32_t keyCount = 0;
    uint32_t nextLeafPageId = INVALID_PAGE_ID;
    IndexPageType type = IndexPageType::LEAF;
};

// A leaf stores 64-bit keys and corresponding table record IDs.
struct IndexLeafEntry {
    int64_t key = 0;
    int32_t recordId = 0;
};

// An internal page stores 64-bit separator keys.
struct IndexInternalEntry {
    int64_t key = 0;
};

// In-memory representation of an index page.
struct IndexPage {
    IndexPageHeader header;

    IndexLeafEntry leafEntries[INDEX_PAGE_MAX_KEYS];

    IndexInternalEntry internalEntries[INDEX_PAGE_MAX_KEYS];

    uint32_t childPageIds[INDEX_PAGE_MAX_KEYS + 1];

    IndexPage() = default;
};

// Writes a 32-bit unsigned integer in little-endian format.
inline void writeUint32(
    PageBuffer& buffer,
    size_t& offset,
    uint32_t value
) {
    if (offset + 4 > PAGE_SIZE) {
        throw runtime_error("Index page serialization overflow");
    }

    for (int i = 0; i < 4; i++) {
        buffer[offset++] = static_cast<char>(
            (value >> (i * 8)) & 0xFF
        );
    }
}

// Reads a 32-bit unsigned integer in little-endian format.
inline bool readUint32(
    const PageBuffer& buffer,
    size_t& offset,
    uint32_t& value
) {
    if (offset + 4 > PAGE_SIZE) {
        return false;
    }

    value = 0;

    for (int i = 0; i < 4; i++) {
        uint32_t byte =
            static_cast<unsigned char>(buffer[offset++]);

        value |= byte << (i * 8);
    }

    return true;
}

// Writes a 64-bit unsigned integer in little-endian format.
inline void writeUint64(
    PageBuffer& buffer,
    size_t& offset,
    uint64_t value
) {
    if (offset + 8 > PAGE_SIZE) {
        throw runtime_error("Index page serialization overflow");
    }

    for (int i = 0; i < 8; i++) {
        buffer[offset++] = static_cast<char>(
            (value >> (i * 8)) & 0xFF
        );
    }
}

// Reads a 64-bit unsigned integer in little-endian format.
inline bool readUint64(
    const PageBuffer& buffer,
    size_t& offset,
    uint64_t& value
) {
    if (offset + 8 > PAGE_SIZE) {
        return false;
    }

    value = 0;

    for (int i = 0; i < 8; i++) {
        uint64_t byte =
            static_cast<unsigned char>(buffer[offset++]);

        value |= byte << (i * 8);
    }

    return true;
}

// Writes a signed 64-bit integer without changing its bit pattern.
inline void writeInt64(
    PageBuffer& buffer,
    size_t& offset,
    int64_t value
) {
    writeUint64(buffer, offset, static_cast<uint64_t>(value));
}

// Reads a signed 64-bit integer without losing its bit pattern.
inline bool readInt64(
    const PageBuffer& buffer,
    size_t& offset,
    int64_t& value
) {
    uint64_t rawValue;

    if (!readUint64(buffer, offset, rawValue)) {
        return false;
    }

    memcpy(&value, &rawValue, sizeof(value));

    return true;
}

// Serializes an index page into exactly PAGE_SIZE bytes.
inline PageBuffer serializeIndexPage(const IndexPage& page) {
    PageBuffer buffer{};

    if (page.header.pageId == INVALID_PAGE_ID) {
        throw runtime_error("Cannot serialize index page without page ID");
    }

    if (page.header.keyCount > INDEX_PAGE_MAX_KEYS) {
        throw runtime_error("Too many index page keys");
    }

    if (page.header.type != IndexPageType::LEAF &&
        page.header.type != IndexPageType::INTERNAL) {
        throw runtime_error("Invalid index page type");
    }

    size_t offset = 0;

    // Write the format identification fields.
    writeUint32(buffer, offset, INDEX_PAGE_MAGIC);
    writeUint32(buffer, offset, INDEX_PAGE_VERSION);

    // Write common page metadata.
    writeUint32(buffer, offset, page.header.pageId);
    writeUint32(buffer, offset, page.header.parentPageId);
    writeUint32(
        buffer,
        offset,
        static_cast<uint32_t>(page.header.type)
    );
    writeUint32(buffer, offset, page.header.keyCount);
    writeUint32(buffer, offset, page.header.nextLeafPageId);

    if (page.header.type == IndexPageType::LEAF) {

        // Leaf pages store 64-bit key and 32-bit record ID pairs.
        for (uint32_t i = 0; i < page.header.keyCount; i++) {
            writeInt64(
                buffer,
                offset,
                page.leafEntries[i].key
            );

            writeUint32(
                buffer,
                offset,
                static_cast<uint32_t>(page.leafEntries[i].recordId)
            );
        }
    }
    else {

        // Internal pages store 64-bit separator keys first.
        for (uint32_t i = 0; i < page.header.keyCount; i++) {
            writeInt64(
                buffer,
                offset,
                page.internalEntries[i].key
            );
        }

        // Then store one more child than the number of keys.
        for (uint32_t i = 0; i <= page.header.keyCount; i++) {
            writeUint32(buffer, offset, page.childPageIds[i]);
        }
    }

    // The remaining bytes stay zero-filled.
    return buffer;
}

// Reconstructs an index page from its disk representation.
inline bool deserializeIndexPage(
    const PageBuffer& buffer,
    IndexPage& page
) {
    size_t offset = 0;

    uint32_t magic;
    uint32_t version;
    uint32_t pageId;
    uint32_t parentPageId;
    uint32_t pageType;
    uint32_t keyCount;
    uint32_t nextLeafPageId;

    // Read and validate the format identification fields.
    if (!readUint32(buffer, offset, magic) ||
        !readUint32(buffer, offset, version)) {
        return false;
    }

    if (magic != INDEX_PAGE_MAGIC ||
        version != INDEX_PAGE_VERSION) {
        return false;
    }

    // Read common page metadata.
    if (!readUint32(buffer, offset, pageId) ||
        !readUint32(buffer, offset, parentPageId) ||
        !readUint32(buffer, offset, pageType) ||
        !readUint32(buffer, offset, keyCount) ||
        !readUint32(buffer, offset, nextLeafPageId)) {
        return false;
    }

    // Reject invalid page metadata.
    if (pageId == INVALID_PAGE_ID ||
        keyCount > INDEX_PAGE_MAX_KEYS) {
        return false;
    }

    if (pageType != static_cast<uint32_t>(IndexPageType::LEAF) &&
        pageType != static_cast<uint32_t>(IndexPageType::INTERNAL)) {
        return false;
    }

    // Build the header only after its fields pass validation.
    IndexPage loadedPage;

    loadedPage.header.pageId = pageId;
    loadedPage.header.parentPageId = parentPageId;
    loadedPage.header.keyCount = keyCount;
    loadedPage.header.nextLeafPageId = nextLeafPageId;
    loadedPage.header.type = static_cast<IndexPageType>(pageType);

    if (loadedPage.header.type == IndexPageType::LEAF) {

        // Read 64-bit key and 32-bit record ID pairs.
        for (uint32_t i = 0; i < keyCount; i++) {
            int64_t key;
            uint32_t recordId;

            if (!readInt64(buffer, offset, key) ||
                !readUint32(buffer, offset, recordId)) {
                return false;
            }

            loadedPage.leafEntries[i].key = key;
            loadedPage.leafEntries[i].recordId =
                static_cast<int32_t>(recordId);
        }
    }
    else {

        // Read 64-bit separator keys.
        for (uint32_t i = 0; i < keyCount; i++) {
            int64_t key;

            if (!readInt64(buffer, offset, key)) {
                return false;
            }

            loadedPage.internalEntries[i].key = key;
        }

        // Read the child page IDs.
        for (uint32_t i = 0; i <= keyCount; i++) {
            if (!readUint32(
                    buffer,
                    offset,
                    loadedPage.childPageIds[i])) {
                return false;
            }
        }
    }

    // Replace the destination only after successful deserialization.
    page = loadedPage;

    return true;
}
