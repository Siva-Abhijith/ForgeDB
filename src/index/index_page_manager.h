
#pragma once

#include <bits/stdc++.h>
#include "index_page.h"
#include "storage/disk_manager.h"

using namespace std;

// Manages persistent index pages inside the database file.
class IndexPageManager {
private:
    DiskManager& diskManager;

public:
    // Uses the existing database disk manager.
    explicit IndexPageManager(DiskManager& disk)
        : diskManager(disk) {
    }

    // Allocates the next page at the end of the database file.
    // The supplied page is assigned an ID and immediately persisted.
    uint32_t allocatePage(IndexPage& page) {
        uint32_t pageId = diskManager.getPageCount();

        if (pageId == INVALID_PAGE_ID) {
            throw runtime_error("Index page ID limit reached");
        }

        page.header.pageId = pageId;

        PageBuffer buffer = serializeIndexPage(page);

        diskManager.writePage(pageId, buffer.data());

        return pageId;
    }

    // Writes an existing index page to disk.
    void writePage(const IndexPage& page) {
        uint32_t pageId = page.header.pageId;

        if (pageId == INVALID_PAGE_ID) {
            throw runtime_error("Cannot write index page without page ID");
        }

        // Only overwrite pages that already exist.
        if (pageId >= diskManager.getPageCount()) {
            throw runtime_error("Index page does not exist on disk");
        }

        PageBuffer buffer = serializeIndexPage(page);

        diskManager.writePage(pageId, buffer.data());
    }

    // Reads and validates an index page from disk.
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

        // Make sure the requested ID matches the stored page ID.
        if (loadedPage.header.pageId != pageId) {
            return false;
        }

        result = loadedPage;

        return true;
    }
};
