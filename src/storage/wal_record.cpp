
#include "wal_record.h"

#include <cstring>
#include <limits>
#include <stdexcept>
#include <utility>
#include <algorithm>

// WAL header byte offsets.
namespace {

constexpr size_t MAGIC_OFFSET = 0;
constexpr size_t VERSION_OFFSET = 4;
constexpr size_t TYPE_OFFSET = 6;
constexpr size_t LENGTH_OFFSET = 8;
constexpr size_t LSN_OFFSET = 12;
constexpr size_t TRANSACTION_ID_OFFSET = 20;
constexpr size_t PAGE_ID_OFFSET = 28;
constexpr size_t PREVIOUS_LSN_OFFSET = 32;
constexpr size_t CHECKSUM_OFFSET = 40;

// A page update contains exactly two complete page images.
constexpr size_t WAL_PAGE_UPDATE_PAYLOAD_SIZE =
    WAL_PAGE_IMAGE_SIZE * 2;

// Write a 16-bit integer in little-endian format.
void writeUint16(uint8_t* buffer, size_t offset, uint16_t value) {
    buffer[offset] = static_cast<uint8_t>(value);
    buffer[offset + 1] = static_cast<uint8_t>(value >> 8);
}

// Write a 32-bit integer in little-endian format.
void writeUint32(uint8_t* buffer, size_t offset, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        buffer[offset + i] =
            static_cast<uint8_t>(value >> (i * 8));
    }
}

// Write a 64-bit integer in little-endian format.
void writeUint64(uint8_t* buffer, size_t offset, uint64_t value) {
    for (int i = 0; i < 8; i++) {
        buffer[offset + i] =
            static_cast<uint8_t>(value >> (i * 8));
    }
}

// Read a 16-bit little-endian integer.
uint16_t readUint16(const uint8_t* buffer, size_t offset) {
    return static_cast<uint16_t>(
        buffer[offset] |
        (static_cast<uint16_t>(buffer[offset + 1]) << 8)
    );
}

// Read a 32-bit little-endian integer.
uint32_t readUint32(const uint8_t* buffer, size_t offset) {
    uint32_t value = 0;

    for (int i = 0; i < 4; i++) {
        value |= static_cast<uint32_t>(buffer[offset + i])
            << (i * 8);
    }

    return value;
}

// Read a 64-bit little-endian integer.
uint64_t readUint64(const uint8_t* buffer, size_t offset) {
    uint64_t value = 0;

    for (int i = 0; i < 8; i++) {
        value |= static_cast<uint64_t>(buffer[offset + i])
            << (i * 8);
    }

    return value;
}

// Check whether a numeric value represents a known record type.
bool isValidRecordType(uint16_t type) {
    return type >= static_cast<uint16_t>(WalRecordType::BEGIN) &&
           type <= static_cast<uint16_t>(WalRecordType::CHECKPOINT);
}

void setError(std::string* error, const std::string& message) {
    if (error != nullptr) {
        *error = message;
    }
}

} // namespace

// CRC32 detects accidental corruption in WAL records.
uint32_t calculateWalChecksum(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;

    for (size_t i = 0; i < size; i++) {
        uint8_t byte = data[i];

        // The checksum field occupies bytes 40 through 43.
        if (i >= CHECKSUM_OFFSET &&
            i < CHECKSUM_OFFSET + 4) {
            byte = 0;
        }

        crc ^= byte;

        for (int bit = 0; bit < 8; bit++) {
            if (crc & 1u) {
                crc = (crc >> 1) ^ 0xEDB88320u;
            } else {
                crc >>= 1;
            }
        }
    }

    return ~crc;
}

// Convert a WAL record into a portable byte sequence.
std::vector<uint8_t> serializeWalRecord(const WalRecord& record) {
    if (record.payload.size() > WAL_MAX_PAYLOAD_SIZE) {
        throw std::length_error(
            "WAL record payload exceeds maximum permitted size"
        );
    }

    uint16_t type = static_cast<uint16_t>(record.type);

    if (!isValidRecordType(type)) {
        throw std::invalid_argument("Invalid WAL record type");
    }

    size_t totalSize =
        WAL_RECORD_HEADER_SIZE + record.payload.size();

    if (totalSize > std::numeric_limits<uint32_t>::max()) {
        throw std::length_error("WAL record is too large");
    }

    std::vector<uint8_t> buffer(totalSize, 0);

    // Write the record signature.
    writeUint32(buffer.data(), MAGIC_OFFSET, WAL_RECORD_MAGIC);

    // Write the format version.
    writeUint16(buffer.data(), VERSION_OFFSET, WAL_FORMAT_VERSION);

    // Write the operation type.
    writeUint16(buffer.data(), TYPE_OFFSET, type);

    // Write the complete serialized record size.
    writeUint32(
        buffer.data(),
        LENGTH_OFFSET,
        static_cast<uint32_t>(totalSize)
    );

    // Write transaction and page metadata.
    writeUint64(buffer.data(), LSN_OFFSET, record.lsn);
    writeUint64(buffer.data(), TRANSACTION_ID_OFFSET, record.transactionId);
    writeUint32(buffer.data(), PAGE_ID_OFFSET, record.pageId);
    writeUint64(buffer.data(), PREVIOUS_LSN_OFFSET, record.previousLsn);

    // Copy the operation-specific payload.
    if (!record.payload.empty()) {
        std::memcpy(
            buffer.data() + WAL_RECORD_HEADER_SIZE,
            record.payload.data(),
            record.payload.size()
        );
    }

    // Calculate and store the checksum.
    uint32_t checksum = calculateWalChecksum(
        buffer.data(),
        buffer.size()
    );

    writeUint32(buffer.data(), CHECKSUM_OFFSET, checksum);

    return buffer;
}

// Validate and reconstruct a WAL record from disk bytes.
bool deserializeWalRecord(
    const uint8_t* data,
    size_t size,
    WalRecord& record,
    std::string* error
) {
    if (data == nullptr) {
        setError(error, "Null WAL record buffer");
        return false;
    }

    if (size < WAL_RECORD_HEADER_SIZE) {
        setError(error, "WAL record header is incomplete");
        return false;
    }

    // Validate the record signature.
    if (readUint32(data, MAGIC_OFFSET) != WAL_RECORD_MAGIC) {
        setError(error, "Invalid WAL record magic");
        return false;
    }

    // Validate the format version.
    uint16_t version = readUint16(data, VERSION_OFFSET);

    if (version != WAL_FORMAT_VERSION) {
        setError(error, "Unsupported WAL record version");
        return false;
    }

    // Validate the record type.
    uint16_t type = readUint16(data, TYPE_OFFSET);

    if (!isValidRecordType(type)) {
        setError(error, "Unknown WAL record type");
        return false;
    }

    // Validate the serialized length.
    uint32_t totalLength = readUint32(data, LENGTH_OFFSET);

    if (totalLength < WAL_RECORD_HEADER_SIZE) {
        setError(error, "Invalid WAL record length");
        return false;
    }

    if (totalLength > WAL_RECORD_HEADER_SIZE + WAL_MAX_PAYLOAD_SIZE) {
        setError(error, "WAL record exceeds maximum permitted size");
        return false;
    }

    if (totalLength != size) {
        setError(error, "WAL record length does not match buffer size");
        return false;
    }

    // Verify the checksum before trusting record contents.
    uint32_t storedChecksum = readUint32(data, CHECKSUM_OFFSET);

    uint32_t calculatedChecksum = calculateWalChecksum(data, size);

    if (storedChecksum != calculatedChecksum) {
        setError(error, "WAL record checksum mismatch");
        return false;
    }

    // Construct a temporary record first.
    // The caller's existing record remains unchanged on failure.
    WalRecord decoded;

    decoded.type = static_cast<WalRecordType>(type);
    decoded.lsn = readUint64(data, LSN_OFFSET);
    decoded.transactionId = readUint64(data, TRANSACTION_ID_OFFSET);
    decoded.pageId = readUint32(data, PAGE_ID_OFFSET);
    decoded.previousLsn = readUint64(data, PREVIOUS_LSN_OFFSET);

    size_t payloadSize = totalLength - WAL_RECORD_HEADER_SIZE;

    decoded.payload.assign(
        data + WAL_RECORD_HEADER_SIZE,
        data + totalLength
    );

    record = std::move(decoded);

    if (error != nullptr) {
        error->clear();
    }

    return true;
}

// Serialize the before-image followed by the after-image.
std::vector<uint8_t> serializePageUpdatePayload(
    const WalPageUpdatePayload& payload
) {
    std::vector<uint8_t> result(WAL_PAGE_UPDATE_PAYLOAD_SIZE);

    std::copy(
        payload.beforeImage.begin(),
        payload.beforeImage.end(),
        result.begin()
    );

    std::copy(
        payload.afterImage.begin(),
        payload.afterImage.end(),
        result.begin() + WAL_PAGE_IMAGE_SIZE
    );

    return result;
}

// Decode exactly two page images without partially modifying the result.
bool deserializePageUpdatePayload(
    const std::vector<uint8_t>& payload,
    WalPageUpdatePayload& result,
    std::string* error
) {
    if (payload.size() != WAL_PAGE_UPDATE_PAYLOAD_SIZE) {
        setError(
            error,
            "Page update payload must contain exactly two page images"
        );
        return false;
    }

    // Decode into a temporary object for failure safety.
    WalPageUpdatePayload decoded;

    std::copy_n(
        payload.begin(),
        WAL_PAGE_IMAGE_SIZE,
        decoded.beforeImage.begin()
    );

    std::copy_n(
        payload.begin() + WAL_PAGE_IMAGE_SIZE,
        WAL_PAGE_IMAGE_SIZE,
        decoded.afterImage.begin()
    );

    result = decoded;

    if (error != nullptr) {
        error->clear();
    }

    return true;
}
