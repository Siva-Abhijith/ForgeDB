#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <random>

#include "page.h"

// Current on-disk database format version.
static constexpr uint32_t DATABASE_FILE_FORMAT_VERSION = 1;

// Number of bytes reserved for the database file header.
static constexpr size_t DATABASE_FILE_HEADER_SIZE = 64;

// Database file magic signature: "FORGEDB1".
static constexpr std::array<uint8_t, 8> DATABASE_FILE_MAGIC = {
    'F', 'O', 'R', 'G', 'E', 'D', 'B', '1'
};

// In-memory representation of the database file header.
struct DatabaseFileHeader {
    uint32_t formatVersion = DATABASE_FILE_FORMAT_VERSION;
    uint32_t pageSize = PAGE_SIZE;
    std::array<uint8_t, 16> databaseId{};
};

// Write a 32-bit integer in little-endian format.
inline void writeHeaderUint32(char* buffer, size_t offset, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        buffer[offset + i] =
            static_cast<char>((value >> (i * 8)) & 0xFF);
    }
}

// Read a 32-bit little-endian integer.
inline uint32_t readHeaderUint32(const char* buffer, size_t offset) {
    uint32_t value = 0;

    for (int i = 0; i < 4; i++) {
        value |= static_cast<uint32_t>(
            static_cast<uint8_t>(buffer[offset + i])
        ) << (i * 8);
    }

    return value;
}

// Calculate an FNV-1a checksum over the complete header page.
// The checksum field itself is treated as zero.
inline uint32_t calculateHeaderChecksum(const char* buffer) {
    uint32_t hash = 2166136261u;

    for (size_t i = 0; i < PAGE_SIZE; i++) {
        uint8_t byte = static_cast<uint8_t>(buffer[i]);

        // Checksum is stored at bytes 36-39.
        if (i >= 36 && i < 40) {
            byte = 0;
        }

        hash ^= byte;
        hash *= 16777619u;
    }

    return hash;
}

// Generate a new database identity.
inline std::array<uint8_t, 16> generateDatabaseId() {
    std::array<uint8_t, 16> id{};
    std::random_device random;

    for (auto& byte : id) {
        byte = static_cast<uint8_t>(random());
    }

    // Set UUID version 4 and variant bits.
    id[6] = static_cast<uint8_t>((id[6] & 0x0F) | 0x40);
    id[8] = static_cast<uint8_t>((id[8] & 0x3F) | 0x80);

    return id;
}

// Serialize the header into a complete database header page.
inline void serializeDatabaseFileHeader(
    const DatabaseFileHeader& header,
    char* buffer
) {
    std::memset(buffer, 0, PAGE_SIZE);

    std::memcpy(
        buffer,
        DATABASE_FILE_MAGIC.data(),
        DATABASE_FILE_MAGIC.size()
    );

    writeHeaderUint32(buffer, 8, header.formatVersion);
    writeHeaderUint32(buffer, 12, DATABASE_FILE_HEADER_SIZE);
    writeHeaderUint32(buffer, 16, header.pageSize);

    std::memcpy(
        buffer + 20,
        header.databaseId.data(),
        header.databaseId.size()
    );

    uint32_t checksum = calculateHeaderChecksum(buffer);
    writeHeaderUint32(buffer, 36, checksum);
}

// Check whether a page begins with the ForgeDB file signature.
inline bool hasDatabaseFileMagic(const char* buffer) {
    return std::memcmp(
        buffer,
        DATABASE_FILE_MAGIC.data(),
        DATABASE_FILE_MAGIC.size()
    ) == 0;
}

// Deserialize and validate a database header page.
inline bool deserializeDatabaseFileHeader(
    const char* buffer,
    DatabaseFileHeader& header
) {
    if (!hasDatabaseFileMagic(buffer)) {
        return false;
    }

    uint32_t version = readHeaderUint32(buffer, 8);
    uint32_t headerSize = readHeaderUint32(buffer, 12);
    uint32_t pageSize = readHeaderUint32(buffer, 16);
    uint32_t storedChecksum = readHeaderUint32(buffer, 36);

    if (version != DATABASE_FILE_FORMAT_VERSION) {
        return false;
    }

    if (headerSize != DATABASE_FILE_HEADER_SIZE) {
        return false;
    }

    if (pageSize != PAGE_SIZE) {
        return false;
    }

    if (storedChecksum != calculateHeaderChecksum(buffer)) {
        return false;
    }

    header.formatVersion = version;
    header.pageSize = pageSize;

    std::memcpy(
        header.databaseId.data(),
        buffer + 20,
        header.databaseId.size()
    );

    return true;
}