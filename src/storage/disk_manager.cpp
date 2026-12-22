
#include "disk_manager.h"

#include <cerrno>
#include <limits>
#include <stdexcept>
#include <system_error>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Physical page zero is reserved for the database file header.
// Logical data page zero therefore begins at physical offset PAGE_SIZE.
constexpr uint64_t DATA_START_OFFSET = PAGE_SIZE;

uint64_t getPhysicalOffset(uint32_t pageId) {
    return DATA_START_OFFSET +
        static_cast<uint64_t>(pageId) * PAGE_SIZE;
}

} // namespace

DiskManager::DiskManager(const std::string& filename)
    : filename(filename) {

    fileDescriptor = open(
        filename.c_str(),
        O_RDWR | O_CREAT,
        0644
    );

    if (fileDescriptor < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to open database file: " + filename
        );
    }

    try {
        initializeOrValidateHeader();
    } catch (...) {
        close(fileDescriptor);
        fileDescriptor = -1;
        throw;
    }
}

DiskManager::~DiskManager() {
    if (fileDescriptor >= 0) {
        close(fileDescriptor);
    }
}

void DiskManager::writeFullyAt(
    const char* data,
    uint64_t size,
    uint64_t offset
) {
    uint64_t written = 0;

    while (written < size) {
        ssize_t result = pwrite(
            fileDescriptor,
            data + written,
            static_cast<size_t>(size - written),
            static_cast<off_t>(offset + written)
        );

        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }

            throw std::system_error(
                errno,
                std::generic_category(),
                "Database file write failed"
            );
        }

        if (result == 0) {
            throw std::runtime_error(
                "Database file write made no progress"
            );
        }

        written += static_cast<uint64_t>(result);
    }
}

void DiskManager::readFullyAt(
    char* data,
    uint64_t size,
    uint64_t offset
) {
    uint64_t bytesRead = 0;

    while (bytesRead < size) {
        ssize_t result = pread(
            fileDescriptor,
            data + bytesRead,
            static_cast<size_t>(size - bytesRead),
            static_cast<off_t>(offset + bytesRead)
        );

        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }

            throw std::system_error(
                errno,
                std::generic_category(),
                "Database file read failed"
            );
        }

        if (result == 0) {
            throw std::runtime_error(
                "Database file is truncated or requested page does not exist"
            );
        }

        bytesRead += static_cast<uint64_t>(result);
    }
}

void DiskManager::initializeOrValidateHeader() {
    struct stat fileInfo {};

    if (fstat(fileDescriptor, &fileInfo) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to inspect database file"
        );
    }

    // An empty file is a new database.
    if (fileInfo.st_size == 0) {
        databaseHeader.databaseId = generateDatabaseId();

        PageBuffer headerPage{};
        serializeDatabaseFileHeader(
            databaseHeader,
            headerPage.data()
        );

        writeFullyAt(
            headerPage.data(),
            PAGE_SIZE,
            0
        );

        if (fsync(fileDescriptor) < 0) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to sync database header"
            );
        }

        return;
    }

    // A non-empty file must contain a complete header page.
    if (fileInfo.st_size < static_cast<off_t>(PAGE_SIZE)) {
        throw std::runtime_error(
            "Database file is truncated: incomplete header"
        );
    }

    PageBuffer headerPage{};

    readFullyAt(
        headerPage.data(),
        PAGE_SIZE,
        0
    );

    // Do not silently reinterpret or overwrite legacy files.
    if (!hasDatabaseFileMagic(headerPage.data())) {
        throw std::runtime_error(
            "Legacy ForgeDB database format detected. "
            "Explicit migration is required."
        );
    }

    if (!deserializeDatabaseFileHeader(
        headerPage.data(),
        databaseHeader
    )) {
        throw std::runtime_error(
            "Invalid or unsupported ForgeDB database file header"
        );
    }

    // The remaining file must consist of complete data pages.
    uint64_t dataSize =
        static_cast<uint64_t>(fileInfo.st_size) - PAGE_SIZE;

    if (dataSize % PAGE_SIZE != 0) {
        throw std::runtime_error(
            "Database file has an incomplete data page"
        );
    }
}

void DiskManager::writePage(
    uint32_t pageId,
    const char* data
) {
    if (data == nullptr) {
        throw std::invalid_argument(
            "Cannot write a null page buffer"
        );
    }

    uint64_t offset = getPhysicalOffset(pageId);

    if (offset > static_cast<uint64_t>(
        std::numeric_limits<off_t>::max()
    ) - PAGE_SIZE) {
        throw std::overflow_error(
            "Database page offset exceeds supported file size"
        );
    }

    writeFullyAt(
        data,
        PAGE_SIZE,
        offset
    );

    if (fsync(fileDescriptor) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to sync database page"
        );
    }
}

void DiskManager::readPage(
    uint32_t pageId,
    char* data
) {
    if (data == nullptr) {
        throw std::invalid_argument(
            "Cannot read into a null page buffer"
        );
    }

    uint64_t offset = getPhysicalOffset(pageId);

    if (offset > static_cast<uint64_t>(
        std::numeric_limits<off_t>::max()
    ) - PAGE_SIZE) {
        throw std::overflow_error(
            "Database page offset exceeds supported file size"
        );
    }

    readFullyAt(
        data,
        PAGE_SIZE,
        offset
    );
}

uint32_t DiskManager::reservePage() {
    const uint32_t pageId = getPageCount();
    if (pageId == std::numeric_limits<uint32_t>::max()) {
        throw std::overflow_error("Database page ID limit reached");
    }

    const uint64_t offset = getPhysicalOffset(pageId);
    if (offset > static_cast<uint64_t>(std::numeric_limits<off_t>::max()) - PAGE_SIZE) {
        throw std::overflow_error("Database page offset exceeds supported file size");
    }

    const off_t newSize = static_cast<off_t>(offset + PAGE_SIZE);
    if (ftruncate(fileDescriptor, newSize) < 0) {
        throw std::system_error(errno, std::generic_category(), "Failed to reserve database page");
    }
    if (fsync(fileDescriptor) < 0) {
        throw std::system_error(errno, std::generic_category(), "Failed to sync database page reservation");
    }
    return pageId;
}

uint32_t DiskManager::getPageCount() const {
    struct stat fileInfo {};

    if (fstat(fileDescriptor, &fileInfo) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to inspect database file size"
        );
    }

    if (fileInfo.st_size < static_cast<off_t>(PAGE_SIZE)) {
        throw std::runtime_error(
            "Database file does not contain a complete header"
        );
    }

    uint64_t dataSize =
        static_cast<uint64_t>(fileInfo.st_size) - PAGE_SIZE;

    if (dataSize % PAGE_SIZE != 0) {
        throw std::runtime_error(
            "Database file contains an incomplete data page"
        );
    }

    uint64_t pageCount = dataSize / PAGE_SIZE;

    if (pageCount > std::numeric_limits<uint32_t>::max()) {
        throw std::overflow_error(
            "Database contains too many pages"
        );
    }

    return static_cast<uint32_t>(pageCount);
}

const std::array<uint8_t, 16>& DiskManager::getDatabaseId() const {
    return databaseHeader.databaseId;
}
