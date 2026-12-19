
#include "disk_manager.h"

#include <cerrno>
#include <cstring>
#include <stdexcept>
#include <limits>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// Opens the database file once and keeps it open.
DiskManager::DiskManager(const std::string& filename)
    : filename(filename) {

    fileDescriptor = open(
        filename.c_str(),
        O_RDWR | O_CREAT,
        0644
    );

    if (fileDescriptor < 0) {
        throw std::runtime_error(
            std::string("Could not open database file: ") +
            std::strerror(errno)
        );
    }
}

// Releases the file descriptor when DiskManager is destroyed.
DiskManager::~DiskManager() {
    if (fileDescriptor >= 0) {
        close(fileDescriptor);
        fileDescriptor = -1;
    }
}

// Writes one complete page using the existing file descriptor.
void DiskManager::writePage(uint32_t pageId, const char* data) {

    // Calculate the byte position of the requested page.
    uint64_t offset =
        static_cast<uint64_t>(pageId) * PAGE_SIZE;

    size_t totalWritten = 0;

    // Handle partial writes and interrupted system calls.
    while (totalWritten < PAGE_SIZE) {

        ssize_t written = pwrite(
            fileDescriptor,
            data + totalWritten,
            PAGE_SIZE - totalWritten,
            static_cast<off_t>(offset + totalWritten)
        );

        if (written < 0 && errno == EINTR) {
            continue;
        }

        if (written <= 0) {
            throw std::runtime_error(
                std::string("Failed to write database page: ") +
                std::strerror(errno)
            );
        }

        totalWritten += static_cast<size_t>(written);
    }

    // Preserve durability by synchronizing the file after each page write.
    if (fsync(fileDescriptor) < 0) {
        throw std::runtime_error(
            std::string("Failed to synchronize database file: ") +
            std::strerror(errno)
        );
    }
}

// Reads one complete page using the existing file descriptor.
void DiskManager::readPage(uint32_t pageId, char* data) {

    uint64_t offset =
        static_cast<uint64_t>(pageId) * PAGE_SIZE;

    size_t totalRead = 0;

    // Handle partial reads and interrupted system calls.
    while (totalRead < PAGE_SIZE) {

        ssize_t bytesRead = pread(
            fileDescriptor,
            data + totalRead,
            PAGE_SIZE - totalRead,
            static_cast<off_t>(offset + totalRead)
        );

        if (bytesRead < 0 && errno == EINTR) {
            continue;
        }

        if (bytesRead <= 0) {
            throw std::runtime_error(
                "Could not read complete database page"
            );
        }

        totalRead += static_cast<size_t>(bytesRead);
    }
}

// Returns the number of complete pages in the database file.
uint32_t DiskManager::getPageCount() const {

    struct stat fileInfo{};

    // Read file metadata without reopening the file.
    if (fstat(fileDescriptor, &fileInfo) < 0) {
        throw std::runtime_error(
            std::string("Could not determine database file size: ") +
            std::strerror(errno)
        );
    }

    uint64_t fileSize =
        static_cast<uint64_t>(fileInfo.st_size);

    if (fileSize % PAGE_SIZE != 0) {
        throw std::runtime_error(
            "Database file contains an incomplete page"
        );
    }

    uint64_t pageCount = fileSize / PAGE_SIZE;

    if (pageCount > std::numeric_limits<uint32_t>::max()) {
        throw std::runtime_error("Database contains too many pages");
    }

    return static_cast<uint32_t>(pageCount);
}
