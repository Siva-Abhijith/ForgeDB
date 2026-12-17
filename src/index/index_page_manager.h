
#pragma once

#include <bits/stdc++.h>
#include "index_page.h"
#include "storage/page_allocator.h"

using namespace std;

// Manages persistent index pages using the shared allocator.
class IndexPageManager {
private:
    PageAllocator& pageAllocator;
    DiskManager& diskManager;

public:
    // Both managers must use the same database.
    IndexPageManager(
        PageAllocator& allocator,
        DiskManager& disk
    )
        : pageAllocator(allocator),
          diskManager(disk) {
    }

    // Allocates and immediately persists a new index page.
    uint32_t allocatePage(IndexPage& page) {

        // Reserve a unique page ID.
        uint32_t pageId = pageAllocator.allocatePage();

        page.header.pageId = pageId;

        // Serialize and write the initialized index page.
        PageBuffer buffer = serializeIndexPage(page);

        diskManager.writePage(pageId, buffer.data());

        return pageId;
    }

    // Writes an existing index page.
    void writePage(const IndexPage& page) {

        uint32_t pageId = page.header.pageId;

        if (pageId == INVALID_PAGE_ID) {
            throw runtime_error(
                "Cannot write index page without page ID"
            );
        }

        if (pageId >= diskManager.getPageCount()) {
            throw runtime_error(
                "Index page does not exist on disk"
            );
        }

        PageBuffer buffer = serializeIndexPage(page);

        diskManager.writePage(pageId, buffer.data());
    }

    // Reads and validates an index page.
    bool readPage(uint32_t pageId, IndexPage& result) {

        if (pageId >= diskManager.getPageCount()) {
            return false;
        }

        PageBuffer buffer{};

        diskManager.readPage(pageId, buffer.data());

        IndexPage loadedPage;

        if (!deserializeIndexPage(buffer, loadedPage)) {
            return false;
        }

        if (loadedPage.header.pageId != pageId) {
            return false;
        }

        result = loadedPage;

        return true;
    }
};
