#pragma once

#include <cstdint>

// Packs a data page ID and slot ID into one 64-bit index value.
// The upper 32 bits store the page ID; the lower 32 bits store the slot ID.
inline uint64_t encodeRecordLocation(uint32_t pageId, uint32_t slotId) {
    return (static_cast<uint64_t>(pageId) << 32) |
           static_cast<uint64_t>(slotId);
}

// Extracts the data page ID from a packed record location.
inline uint32_t decodeRecordPageId(uint64_t location) {
    return static_cast<uint32_t>(location >> 32);
}

// Extracts the slot ID from a packed record location.
inline uint32_t decodeRecordSlotId(uint64_t location) {
    return static_cast<uint32_t>(location & 0xFFFFFFFFULL);
}