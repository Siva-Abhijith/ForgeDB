
#include "wal_manager.h"

#include <cerrno>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// WAL record length is stored at byte offset 8.
constexpr uint64_t RECORD_LENGTH_OFFSET = 8;

uint32_t readUint32(const uint8_t* data, size_t offset) {
    uint32_t value = 0;

    for (int i = 0; i < 4; i++) {
        value |= static_cast<uint32_t>(data[offset + i])
            << (i * 8);
    }

    return value;
}

} // namespace

WalManager::WalManager(const std::string& filename)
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
            "Failed to open WAL file: " + filename
        );
    }

    try {
        initialize();
    } catch (...) {
        close(fileDescriptor);
        fileDescriptor = -1;
        throw;
    }
}

WalManager::~WalManager() {
    if (fileDescriptor >= 0) {
        close(fileDescriptor);
    }
}

void WalManager::writeFullyAt(
    const uint8_t* data,
    uint64_t size,
    uint64_t offset
) const {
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
                "WAL write failed"
            );
        }

        if (result == 0) {
            throw std::runtime_error(
                "WAL write made no progress"
            );
        }

        written += static_cast<uint64_t>(result);
    }
}

void WalManager::readFullyAt(
    uint8_t* data,
    uint64_t size,
    uint64_t offset
) const {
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
                "WAL read failed"
            );
        }

        if (result == 0) {
            throw std::runtime_error(
                "Unexpected end of WAL file"
            );
        }

        bytesRead += static_cast<uint64_t>(result);
    }
}

void WalManager::initialize() {
    std::lock_guard<std::mutex> lock(mutex);

    struct stat fileInfo {};

    if (fstat(fileDescriptor, &fileInfo) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "Failed to inspect WAL file"
        );
    }

    if (fileInfo.st_size < 0) {
        throw std::runtime_error(
            "Invalid WAL file size"
        );
    }

    uint64_t currentSize =
        static_cast<uint64_t>(fileInfo.st_size);

    uint64_t offset = 0;
    uint64_t previousLsn = 0;

    while (offset < currentSize) {
        uint64_t remaining = currentSize - offset;

        // An incomplete final header can result from an interrupted write.
        if (remaining < WAL_RECORD_HEADER_SIZE) {
            break;
        }

        uint8_t header[WAL_RECORD_HEADER_SIZE]{};

        readFullyAt(
            header,
            WAL_RECORD_HEADER_SIZE,
            offset
        );

        uint32_t recordLength = readUint32(
            header,
            RECORD_LENGTH_OFFSET
        );

        // Reject impossible record lengths.
        if (recordLength < WAL_RECORD_HEADER_SIZE ||
            recordLength >
                WAL_RECORD_HEADER_SIZE + WAL_MAX_PAYLOAD_SIZE) {

            throw std::runtime_error(
                "Invalid WAL record length at offset " +
                std::to_string(offset)
            );
        }

        // An incomplete final record is treated as a torn append.
        if (recordLength > remaining) {
            break;
        }

        std::vector<uint8_t> bytes(recordLength);

        readFullyAt(
            bytes.data(),
            recordLength,
            offset
        );

        WalRecord record;
        std::string error;

        if (!deserializeWalRecord(
            bytes.data(),
            bytes.size(),
            record,
            &error
        )) {
            throw std::runtime_error(
                "Corrupted WAL record at offset " +
                std::to_string(offset) +
                ": " + error
            );
        }

        // WAL LSNs must start at 1 and remain consecutive.
        if (previousLsn ==
                std::numeric_limits<uint64_t>::max() ||
            record.lsn != previousLsn + 1) {

            throw std::runtime_error(
                "WAL records contain missing or invalid LSNs"
            );
        }

        previousLsn = record.lsn;
        offset += recordLength;
    }

    // Remove only an incomplete final record.
    if (offset != currentSize) {
        if (offset >
            static_cast<uint64_t>(
                std::numeric_limits<off_t>::max()
            )) {
            throw std::overflow_error(
                "WAL file offset exceeds supported file size"
            );
        }

        if (ftruncate(
            fileDescriptor,
            static_cast<off_t>(offset)
        ) < 0) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to remove incomplete WAL tail"
            );
        }

        if (fsync(fileDescriptor) < 0) {
            throw std::system_error(
                errno,
                std::generic_category(),
                "Failed to sync repaired WAL file"
            );
        }
    }

    fileSize = offset;

    if (previousLsn == std::numeric_limits<uint64_t>::max()) {
        throw std::overflow_error(
            "WAL LSN space exhausted"
        );
    }

    nextLsn = previousLsn + 1;

    // Durability cannot safely be inferred after reopening.
    durableLsn = 0;
}

uint64_t WalManager::append(WalRecord record) {
    std::lock_guard<std::mutex> lock(mutex);

    if (nextLsn == std::numeric_limits<uint64_t>::max()) {
        throw std::overflow_error(
            "WAL LSN space exhausted"
        );
    }

    record.lsn = nextLsn;

    std::vector<uint8_t> bytes = serializeWalRecord(record);

    const uint64_t maximumOffset =
        static_cast<uint64_t>(
            std::numeric_limits<off_t>::max()
        );

    if (bytes.size() > maximumOffset ||
        fileSize > maximumOffset - bytes.size()) {
        throw std::overflow_error(
            "WAL file exceeds supported file size"
        );
    }

    writeFullyAt(
        bytes.data(),
        bytes.size(),
        fileSize
    );

    fileSize += bytes.size();
    nextLsn++;

    return record.lsn;
}

uint64_t WalManager::appendAndFlush(WalRecord record) {
    uint64_t lsn = append(record);

    flushThrough(lsn);

    return lsn;
}

void WalManager::flush() {
    std::lock_guard<std::mutex> lock(mutex);

    // Nothing new needs to be synchronized.
    if (durableLsn == nextLsn - 1) {
        return;
    }

    if (fsync(fileDescriptor) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "WAL flush failed"
        );
    }

    // All records appended before this fsync are now durable.
    durableLsn = nextLsn - 1;
}

void WalManager::flushThrough(uint64_t lsn) {
    std::lock_guard<std::mutex> lock(mutex);

    if (lsn == 0) {
        return;
    }

    const uint64_t highestAppendedLsn = nextLsn - 1;

    // Reject requests for records that do not exist.
    if (lsn > highestAppendedLsn) {
        throw std::invalid_argument(
            "Cannot flush an LSN that has not been appended"
        );
    }

    // This LSN is already durable.
    if (lsn <= durableLsn) {
        return;
    }

    if (fsync(fileDescriptor) < 0) {
        throw std::system_error(
            errno,
            std::generic_category(),
            "WAL flush through LSN failed"
        );
    }

    // fsync synchronizes the complete file, not just one record.
    durableLsn = highestAppendedLsn;
}

std::vector<WalRecord> WalManager::readAll() const {
    std::lock_guard<std::mutex> lock(mutex);

    std::vector<WalRecord> records;
    uint64_t offset = 0;

    while (offset < fileSize) {
        uint8_t header[WAL_RECORD_HEADER_SIZE]{};

        readFullyAt(
            header,
            WAL_RECORD_HEADER_SIZE,
            offset
        );

        uint32_t recordLength = readUint32(
            header,
            RECORD_LENGTH_OFFSET
        );

        if (recordLength < WAL_RECORD_HEADER_SIZE ||
            recordLength > fileSize - offset) {
            throw std::runtime_error(
                "Invalid record length while reading WAL"
            );
        }

        std::vector<uint8_t> bytes(recordLength);

        readFullyAt(
            bytes.data(),
            recordLength,
            offset
        );

        WalRecord record;
        std::string error;

        if (!deserializeWalRecord(
            bytes.data(),
            bytes.size(),
            record,
            &error
        )) {
            throw std::runtime_error(
                "Invalid WAL record: " + error
            );
        }

        records.push_back(std::move(record));
        offset += recordLength;
    }

    return records;
}

uint64_t WalManager::getNextLsn() const {
    std::lock_guard<std::mutex> lock(mutex);
    return nextLsn;
}

uint64_t WalManager::getFileSize() const {
    std::lock_guard<std::mutex> lock(mutex);
    return fileSize;
}

uint64_t WalManager::getDurableLsn() const {
    std::lock_guard<std::mutex> lock(mutex);
    return durableLsn;
}
