
#pragma once

#include <cstdint>
#include <string>

#include "page.h"

// Manages persistent database pages using a reusable file descriptor.
class DiskManager {
public:
    // Open or create the database file.
    explicit DiskManager(const std::string& filename);

    // Close the database file.
    virtual ~DiskManager();

    // Prevent accidental copying of the file descriptor.
    DiskManager(const DiskManager&) = delete;
    DiskManager& operator=(const DiskManager&) = delete;

    // Write one complete page to disk.
    virtual void writePage(uint32_t pageId, const char* data);

    // Read one complete page from disk.
    virtual void readPage(uint32_t pageId, char* data);

    // Return the number of complete pages stored on disk.
    uint32_t getPageCount() const;

private:
    std::string filename;

    // Reused file descriptor.
    int fileDescriptor = -1;
};
