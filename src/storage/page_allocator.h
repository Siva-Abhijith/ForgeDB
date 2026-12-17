
#pragma once

#include <bits/stdc++.h>
#include "disk_manager.h"

using namespace std;

// Provides one shared page allocation mechanism for ForgeDB.
class PageAllocator {
private:
    DiskManager& diskManager;

public:
    // Use the database's existing disk manager.
    explicit PageAllocator(DiskManager& disk)
        : diskManager(disk) {
    }

    // Reserve the next available page in the database file.
    uint32_t allocatePage() {

        // The next page ID is the current number of stored pages.
        uint32_t pageId = diskManager.getPageCount();

        // Reject the invalid page ID reserved by ForgeDB.
        if (pageId == UINT32_MAX) {
            throw runtime_error("Database page ID limit reached");
        }

        // Write a blank page immediately to reserve this ID.
        // This makes the next allocation receive a different ID.
        PageBuffer emptyPage{};

        diskManager.writePage(pageId, emptyPage.data());

        return pageId;
    }
};
