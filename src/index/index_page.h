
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

// Stores metadata common to every index page.
struct IndexPageHeader {
    uint32_t pageId = INVALID_PAGE_ID;
    uint32_t parentPageId = INVALID_PAGE_ID;
    uint32_t keyCount = 0;
    uint32_t nextLeafPageId = INVALID_PAGE_ID;
    IndexPageType type = IndexPageType::LEAF;
};

// A leaf stores keys and the corresponding table record IDs.
struct IndexLeafEntry {
    int key = 0;
    int recordId = 0;
};

// An internal page stores separator keys and child page IDs.
struct IndexInternalEntry {
    int key = 0;
    uint32_t childPageId = INVALID_PAGE_ID;
};

// Fixed-size index page representation.
struct IndexPage {
    IndexPageHeader header;

    IndexLeafEntry leafEntries[100];

    IndexInternalEntry internalEntries[100];

    uint32_t childPageIds[101];

    IndexPage() = default;
};

// Serializes an index page into exactly PAGE_SIZE bytes.
inline PageBuffer serializeIndexPage(const IndexPage& page) {
    PageBuffer buffer{};

    size_t offset = 0;

    // Write the common page header.
    memcpy(
        buffer.data() + offset,
        &page.header,
        sizeof(IndexPageHeader)
    );

    offset += sizeof(IndexPageHeader);

    // Store the appropriate payload based on page type.
    if (page.header.type == IndexPageType::LEAF) {
        if (page.header.keyCount > 100) {
            throw runtime_error("Too many leaf entries");
        }

        memcpy(
            buffer.data() + offset,
            page.leafEntries,
            page.header.keyCount * sizeof(IndexLeafEntry)
        );
    }
    else if (page.header.type == IndexPageType::INTERNAL) {
        if (page.header.keyCount > 100) {
            throw runtime_error("Too many internal entries");
        }

        memcpy(
            buffer.data() + offset,
            page.internalEntries,
            page.header.keyCount * sizeof(IndexInternalEntry)
        );

        offset += 100 * sizeof(IndexInternalEntry);

        memcpy(
            buffer.data() + offset,
            page.childPageIds,
            (page.header.keyCount + 1) * sizeof(uint32_t)
        );
    }
    else {
        throw runtime_error("Invalid index page type");
    }

    return buffer;
}

// Reconstructs an index page from its disk representation.
inline bool deserializeIndexPage(
    const PageBuffer& buffer,
    IndexPage& page
) {
    size_t offset = 0;

    memcpy(
        &page.header,
        buffer.data() + offset,
        sizeof(IndexPageHeader)
    );

    offset += sizeof(IndexPageHeader);

    if (page.header.keyCount > 100) {
        return false;
    }

    if (page.header.type == IndexPageType::LEAF) {
        memcpy(
            page.leafEntries,
            buffer.data() + offset,
            page.header.keyCount * sizeof(IndexLeafEntry)
        );
    }
    else if (page.header.type == IndexPageType::INTERNAL) {
        memcpy(
            page.internalEntries,
            buffer.data() + offset,
            page.header.keyCount * sizeof(IndexInternalEntry)
        );

        offset += 100 * sizeof(IndexInternalEntry);

        memcpy(
            page.childPageIds,
            buffer.data() + offset,
            (page.header.keyCount + 1) * sizeof(uint32_t)
        );
    }
    else {
        return false;
    }

    return true;
}
