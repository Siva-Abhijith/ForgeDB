#pragma once

#include <cstdint>
#include "disk_manager.h"

// Append-only page allocator. Reservations survive process restarts because
// the database file is extended before an ID is returned.
class PageAllocator {
public:
    explicit PageAllocator(DiskManager& disk) : diskManager(disk) {}

    uint32_t allocatePage() {
        return diskManager.reservePage();
    }

private:
    DiskManager& diskManager;
};
