
#pragma once

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "schema.h"
#include "value.h"

// Maximum encoded size of one record.
// This leaves room for page metadata and slot information.
static constexpr size_t MAX_RECORD_PAYLOAD_SIZE = 4000;

// Writes a 32-bit integer in little-endian byte order.
inline void appendUint32(std::vector<uint8_t>& output, uint32_t value) {
    for (int i = 0; i < 4; i++) {
        output.push_back(static_cast<uint8_t>(value & 0xFF));
        value >>= 8;
    }
}

// Reads a 32-bit little-endian integer.
inline bool readUint32(
    const std::vector<uint8_t>& input,
    size_t& position,
    uint32_t& value
) {
    if (position > input.size() || input.size() - position < 4) {
        return false;
    }

    value = 0;

    for (int i = 0; i < 4; i++) {
        value |= static_cast<uint32_t>(input[position++]) << (i * 8);
    }

    return true;
}

// Writes an INT64 value as eight little-endian bytes.
inline void appendInt64(std::vector<uint8_t>& output, int64_t value) {
    uint64_t bits = static_cast<uint64_t>(value);

    for (int i = 0; i < 8; i++) {
        output.push_back(static_cast<uint8_t>(bits & 0xFF));
        bits >>= 8;
    }
}

// Reads an INT64 value from eight little-endian bytes.
inline bool readInt64(
    const std::vector<uint8_t>& input,
    size_t& position,
    int64_t& value
) {
    if (position > input.size() || input.size() - position < 8) {
        return false;
    }

    uint64_t bits = 0;

    for (int i = 0; i < 8; i++) {
        bits |= static_cast<uint64_t>(input[position++]) << (i * 8);
    }

    // Convert the unsigned bit pattern to a signed value safely.
    if (bits <= static_cast<uint64_t>(
                    std::numeric_limits<int64_t>::max())) {
        value = static_cast<int64_t>(bits);
    } else {
        value = -1 - static_cast<int64_t>(~bits);
    }

    return true;
}

// Encodes one row according to its table schema.
inline bool encodeRecord(
    const TableSchema& schema,
    const Row& row,
    std::vector<uint8_t>& output,
    std::string& error
) {
    output.clear();

    // Validate the schema before encoding.
    if (!schema.isValid(error)) {
        return false;
    }

    if (row.size() != schema.columns.size()) {
        error = "Row value count does not match schema";
        return false;
    }

    for (size_t i = 0; i < row.size(); i++) {
        const ColumnDefinition& column = schema.columns[i];

        if (column.type == ColumnType::INT64) {
            const int64_t* number = std::get_if<int64_t>(&row[i]);

            if (number == nullptr) {
                error = "Expected INT64 value for column: " + column.name;
                output.clear();
                return false;
            }

            appendInt64(output, *number);
        } else if (column.type == ColumnType::TEXT) {
            const std::string* text = std::get_if<std::string>(&row[i]);

            if (text == nullptr) {
                error = "Expected TEXT value for column: " + column.name;
                output.clear();
                return false;
            }

            if (text->size() > std::numeric_limits<uint32_t>::max()) {
                error = "TEXT value is too large";
                output.clear();
                return false;
            }

            appendUint32(output, static_cast<uint32_t>(text->size()));

            output.insert(output.end(), text->begin(), text->end());
        } else {
            error = "Unsupported column type";
            output.clear();
            return false;
        }

        if (output.size() > MAX_RECORD_PAYLOAD_SIZE) {
            error = "Encoded record exceeds maximum size";
            output.clear();
            return false;
        }
    }

    error.clear();
    return true;
}

// Decodes one record using the table schema.
inline bool decodeRecord(
    const TableSchema& schema,
    const std::vector<uint8_t>& input,
    Row& row,
    std::string& error
) {
    row.clear();

    if (!schema.isValid(error)) {
        return false;
    }

    if (input.size() > MAX_RECORD_PAYLOAD_SIZE) {
        error = "Encoded record exceeds maximum size";
        return false;
    }

    size_t position = 0;

    for (const ColumnDefinition& column : schema.columns) {
        if (column.type == ColumnType::INT64) {
            int64_t number = 0;

            if (!readInt64(input, position, number)) {
                error = "Record ended while reading INT64";
                row.clear();
                return false;
            }

            row.push_back(number);
        } else if (column.type == ColumnType::TEXT) {
            uint32_t length = 0;

            if (!readUint32(input, position, length)) {
                error = "Record ended while reading TEXT length";
                row.clear();
                return false;
            }

            if (position > input.size() ||
                length > input.size() - position) {
                error = "Record ended while reading TEXT data";
                row.clear();
                return false;
            }

            std::string text(
                input.begin() + position,
                input.begin() + position + length
            );

            position += length;
            row.push_back(std::move(text));
        } else {
            error = "Unsupported column type";
            row.clear();
            return false;
        }
    }

    // Reject extra bytes instead of silently ignoring corrupt data.
    if (position != input.size()) {
        error = "Record contains unexpected trailing bytes";
        row.clear();
        return false;
    }

    error.clear();
    return true;
}
