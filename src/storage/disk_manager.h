#pragma once

#include <array>
#include <cstdint>
#include <string>

#include "page.h"
#include "database_file_header.h"

class DiskManager {
public:
    explicit DiskManager(const std::string& filename);
    virtual ~DiskManager();

    DiskManager(const DiskManager&) = delete;
    DiskManager& operator=(const DiskManager&) = delete;

    virtual void writePage(uint32_t pageId, const char* data);
    virtual void readPage(uint32_t pageId, char* data);

    // Extends the database by one zero-filled logical page and returns its ID.
    // The file-size reservation is durable, but page contents are not written.
    uint32_t reservePage();

    // Returns the number of logical data pages, excluding the file header.
    uint32_t getPageCount() const;

    // Returns the unique identity of this database file.
    const std::array<uint8_t, 16>& getDatabaseId() const;

private:
    std::string filename;
    int fileDescriptor = -1;

    DatabaseFileHeader databaseHeader;

    // Write all requested bytes, handling partial writes.
    void writeFullyAt(
        const char* data,
        uint64_t size,
        uint64_t offset
    );

    // Read all requested bytes, handling partial reads.
    void readFullyAt(
        char* data,
        uint64_t size,
        uint64_t offset
    );

    // Initialize or validate the database file header.
    void initializeOrValidateHeader();
};