
#pragma once

#include <bits/stdc++.h>
#include "storage/page.h"
#include "index/index_page.h"

using namespace std;

// Identifies persistent B+ tree metadata pages.
static constexpr uint32_t INDEX_METADATA_MAGIC = 0x4647494D;

// Version of the metadata format.
static constexpr uint32_t INDEX_METADATA_VERSION = 1;

// Metadata describing one persistent B+ tree.
struct IndexMetadata {
    uint32_t pageId = INVALID_PAGE_ID;
    uint32_t rootPageId = INVALID_PAGE_ID;
    uint32_t indexId = 0;
};

// Writes a 32-bit unsigned integer in little-endian format.
inline void writeMetadataUint32(
    PageBuffer& buffer,
    size_t& offset,
    uint32_t value
) {
    if (offset + 4 > PAGE_SIZE) {
        throw runtime_error("Index metadata serialization overflow");
    }

    for (int i = 0; i < 4; i++) {
        buffer[offset++] = static_cast<char>(
            (value >> (i * 8)) & 0xFF
        );
    }
}

// Reads a 32-bit unsigned integer in little-endian format.
inline bool readMetadataUint32(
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

// Converts index metadata into a fixed-size disk page.
inline PageBuffer serializeIndexMetadata(
    const IndexMetadata& metadata
) {
    if (metadata.pageId == INVALID_PAGE_ID) {
        throw runtime_error("Invalid index metadata page ID");
    }

    if (metadata.rootPageId == INVALID_PAGE_ID) {
        throw runtime_error("Invalid B+ tree root page ID");
    }

    PageBuffer buffer{};
    size_t offset = 0;

    // Write metadata identification and version.
    writeMetadataUint32(buffer, offset, INDEX_METADATA_MAGIC);
    writeMetadataUint32(buffer, offset, INDEX_METADATA_VERSION);

    // Write metadata fields.
    writeMetadataUint32(buffer, offset, metadata.pageId);
    writeMetadataUint32(buffer, offset, metadata.rootPageId);
    writeMetadataUint32(buffer, offset, metadata.indexId);

    return buffer;
}

// Reconstructs metadata from a disk page.
inline bool deserializeIndexMetadata(
    const PageBuffer& buffer,
    IndexMetadata& metadata
) {
    size_t offset = 0;

    uint32_t magic;
    uint32_t version;
    uint32_t pageId;
    uint32_t rootPageId;
    uint32_t indexId;

    // Read metadata identification fields.
    if (!readMetadataUint32(buffer, offset, magic) ||
        !readMetadataUint32(buffer, offset, version)) {
        return false;
    }

    // Reject unknown formats.
    if (magic != INDEX_METADATA_MAGIC ||
        version != INDEX_METADATA_VERSION) {
        return false;
    }

    // Read the stored metadata.
    if (!readMetadataUint32(buffer, offset, pageId) ||
        !readMetadataUint32(buffer, offset, rootPageId) ||
        !readMetadataUint32(buffer, offset, indexId)) {
        return false;
    }

    // Reject invalid page references.
    if (pageId == INVALID_PAGE_ID ||
        rootPageId == INVALID_PAGE_ID) {
        return false;
    }

    // Update the destination only after validation.
    metadata.pageId = pageId;
    metadata.rootPageId = rootPageId;
    metadata.indexId = indexId;

    return true;
}
