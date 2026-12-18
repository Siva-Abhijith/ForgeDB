
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <vector>
#include <algorithm>  

static constexpr uint32_t SLOTTED_PAGE_SIZE = 4096;
static constexpr uint32_t SLOTTED_PAGE_MAGIC = 0x53475046;
static constexpr uint32_t SLOTTED_PAGE_VERSION = 1;

// Describes one record's location inside the page.
struct SlotEntry {
    uint16_t offset = 0;
    uint16_t length = 0;
    uint8_t occupied = 0;
    uint8_t reserved[3]{};
};

// Header stored at the beginning of every slotted page.
struct SlottedPageHeader {
    uint32_t magic = SLOTTED_PAGE_MAGIC;
    uint32_t version = SLOTTED_PAGE_VERSION;
    uint16_t slotCount = 0;
    uint16_t freeStart = sizeof(SlottedPageHeader);
    uint16_t freeEnd = SLOTTED_PAGE_SIZE;
    uint16_t reserved = 0;
};

using SlottedPageBuffer = std::array<uint8_t, SLOTTED_PAGE_SIZE>;

class SlottedPage {
private:
    SlottedPageBuffer data{};

    // Reads the page header.
    SlottedPageHeader getHeader() const {
        SlottedPageHeader header{};
        std::memcpy(&header, data.data(), sizeof(header));
        return header;
    }

    // Writes the page header.
    void setHeader(const SlottedPageHeader& header) {
        std::memcpy(data.data(), &header, sizeof(header));
    }

    // Reads a slot directory entry.
    bool getSlot(uint32_t index, SlotEntry& slot) const {
        SlottedPageHeader header = getHeader();

        if (index >= header.slotCount) {
            return false;
        }

        size_t position =
            sizeof(SlottedPageHeader) + index * sizeof(SlotEntry);

        if (position + sizeof(SlotEntry) > SLOTTED_PAGE_SIZE) {
            return false;
        }

        std::memcpy(&slot, data.data() + position, sizeof(slot));
        return true;
    }

    // Writes a slot directory entry.
    void setSlot(uint32_t index, const SlotEntry& slot) {
        size_t position =
            sizeof(SlottedPageHeader) + index * sizeof(SlotEntry);

        std::memcpy(data.data() + position, &slot, sizeof(slot));
    }

    // Compacts occupied payloads without changing slot numbers.
    bool compactInternal() {
        if (!isValid()) {
            return false;
        }

        SlottedPageHeader header = getHeader();

        // Build a fresh page buffer.
        SlottedPageBuffer compacted{};
        compacted.fill(0);

        uint16_t newFreeEnd = SLOTTED_PAGE_SIZE;

        // Preserve the existing slot directory size.
        for (uint32_t i = 0; i < header.slotCount; i++) {
            SlotEntry slot{};

            if (!getSlot(i, slot)) {
                return false;
            }

            if (slot.occupied == 0) {
                // Deleted slots remain present and retain their identity.
                slot.offset = 0;
                slot.length = 0;

                size_t position =
                    sizeof(SlottedPageHeader) + i * sizeof(SlotEntry);

                std::memcpy(
                    compacted.data() + position,
                    &slot,
                    sizeof(slot)
                );

                continue;
            }

            // Reserve space for this occupied record.
            newFreeEnd -= slot.length;

            // Copy the payload from its old location.
            std::memcpy(
                compacted.data() + newFreeEnd,
                data.data() + slot.offset,
                slot.length
            );

            // Update the offset while preserving the slot number.
            slot.offset = newFreeEnd;

            size_t position =
                sizeof(SlottedPageHeader) + i * sizeof(SlotEntry);

            std::memcpy(
                compacted.data() + position,
                &slot,
                sizeof(slot)
            );
        }

        header.freeEnd = newFreeEnd;

        // The slot directory itself does not move.
        std::memcpy(
            compacted.data(),
            &header,
            sizeof(header)
        );

        data = compacted;
        return isValid();
    }

public:
    SlottedPage() {
        data.fill(0);

        SlottedPageHeader header{};
        setHeader(header);
    }

    // Returns the total number of slots, including deleted slots.
    uint32_t getSlotCount() const {
        return getHeader().slotCount;
    }

    // Returns the number of occupied records.
    uint32_t getLiveRecordCount() const {
        if (!isValid()) {
            return 0;
        }

        SlottedPageHeader header = getHeader();
        uint32_t count = 0;

        for (uint32_t i = 0; i < header.slotCount; i++) {
            SlotEntry slot{};

            if (getSlot(i, slot) && slot.occupied == 1) {
                count++;
            }
        }

        return count;
    }

    // Returns available contiguous space.
    uint32_t getFreeSpace() const {
        if (!isValid()) {
            return 0;
        }

        SlottedPageHeader header = getHeader();
        return header.freeEnd - header.freeStart;
    }

    // Checks whether a record and a new slot entry can fit.
    bool canInsert(uint32_t length) const {
        if (!isValid() || length == 0 ||
            length > SLOTTED_PAGE_SIZE) {
            return false;
        }

        SlottedPageHeader header = getHeader();

        uint32_t required = sizeof(SlotEntry) + length;

        return required <= header.freeEnd - header.freeStart;
    }

    // Inserts a record and returns its stable slot number.
    bool insertRecord(
        const std::vector<uint8_t>& payload,
        uint32_t& slotId
    ) {
        if (payload.empty() || payload.size() > UINT16_MAX ||
            !canInsert(payload.size())) {
            return false;
        }

        SlottedPageHeader header = getHeader();

        // Allocate payload bytes from the end of the page.
        header.freeEnd -= static_cast<uint16_t>(payload.size());

        std::memcpy(
            data.data() + header.freeEnd,
            payload.data(),
            payload.size()
        );

        SlotEntry slot{};
        slot.offset = header.freeEnd;
        slot.length = static_cast<uint16_t>(payload.size());
        slot.occupied = 1;

        slotId = header.slotCount;

        setSlot(header.slotCount, slot);

        header.slotCount++;
        header.freeStart += sizeof(SlotEntry);

        setHeader(header);
        return true;
    }

    // Reads a record using its stable slot number.
    bool readRecord(
        uint32_t slotId,
        std::vector<uint8_t>& payload
    ) const {
        SlotEntry slot{};

        if (!isValid() ||
            !getSlot(slotId, slot) ||
            slot.occupied != 1) {
            return false;
        }

        payload.assign(
            data.begin() + slot.offset,
            data.begin() + slot.offset + slot.length
        );

        return true;
    }

    // Deletes a record and immediately reclaims its payload space.
    bool deleteRecord(uint32_t slotId) {
        if (!isValid()) {
            return false;
        }

        SlotEntry slot{};

        if (!getSlot(slotId, slot) || slot.occupied != 1) {
            return false;
        }

        // Mark the slot as deleted.
        slot.occupied = 0;
        slot.offset = 0;
        slot.length = 0;

        setSlot(slotId, slot);

        // Move remaining payloads together.
        return compactInternal();
    }

    // Public method for explicitly compacting a page.
    bool compact() {
        return compactInternal();
    }

    // Validates the header, directory and record boundaries.
    bool isValid() const {
        SlottedPageHeader header = getHeader();

        if (header.magic != SLOTTED_PAGE_MAGIC ||
            header.version != SLOTTED_PAGE_VERSION) {
            return false;
        }

        if (header.freeStart < sizeof(SlottedPageHeader) ||
            header.freeStart > header.freeEnd ||
            header.freeEnd > SLOTTED_PAGE_SIZE) {
            return false;
        }

        uint32_t expectedFreeStart =
            sizeof(SlottedPageHeader) +
            header.slotCount * sizeof(SlotEntry);

        if (expectedFreeStart != header.freeStart) {
            return false;
        }

        // Track payload ranges to reject overlapping records.
        std::vector<std::pair<uint32_t, uint32_t>> ranges;

        for (uint32_t i = 0; i < header.slotCount; i++) {
            SlotEntry slot{};

            if (!getSlot(i, slot) || slot.occupied > 1) {
                return false;
            }

            if (slot.occupied == 0) {
                if (slot.offset != 0 || slot.length != 0) {
                    return false;
                }

                continue;
            }

            if (slot.length == 0 ||
                slot.offset < header.freeEnd ||
                slot.offset > SLOTTED_PAGE_SIZE ||
                slot.length > SLOTTED_PAGE_SIZE - slot.offset) {
                return false;
            }

            ranges.push_back({
                slot.offset,
                static_cast<uint32_t>(slot.offset) + slot.length
            });
        }

        // Sort payload ranges and reject overlaps.
        std::sort(ranges.begin(), ranges.end());

        for (size_t i = 1; i < ranges.size(); i++) {
            if (ranges[i].first < ranges[i - 1].second) {
                return false;
            }
        }

        return true;
    }

    // Returns the exact bytes to write to disk.
    SlottedPageBuffer serialize() const {
        return data;
    }

    // Restores a page from disk bytes.
    bool deserialize(const SlottedPageBuffer& buffer) {
        SlottedPage candidate;
        candidate.data = buffer;

        if (!candidate.isValid()) {
            return false;
        }

        data = buffer;
        return true;
    }
};
