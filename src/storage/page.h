
#pragma once

#include <bits/stdc++.h>

using namespace std;

static constexpr uint32_t PAGE_SIZE = 4096;
static constexpr uint32_t NAME_SIZE = 32;

// Record IDs start at 1. ID 0 marks an unused or deleted slot.
static constexpr int EMPTY_RECORD_ID = 0;

struct Record {
    int id = EMPTY_RECORD_ID;
    char name[NAME_SIZE]{};
};

struct PageHeader {
    // This now tracks allocated slots, not the number of live records.
    // Keeping the field name and size preserves the existing header layout.
    uint32_t recordCount = 0;
};

static constexpr uint32_t RECORD_SIZE = sizeof(Record);

static constexpr uint32_t MAX_RECORDS =
    (PAGE_SIZE - sizeof(PageHeader)) / RECORD_SIZE;

struct Page {
    PageHeader header;
    Record records[MAX_RECORDS]{};

    Page() {
        header.recordCount = 0;
    }

    // Appends a record to a new slot.
    // Deleted slots are deliberately not reused.
    bool insertRecord(int id, const char* name) {
        if (id <= EMPTY_RECORD_ID) {
            return false;
        }

        if (header.recordCount >= MAX_RECORDS) {
            return false;
        }

        Record& record = records[header.recordCount];

        record.id = id;

        strncpy(record.name, name, NAME_SIZE - 1);
        record.name[NAME_SIZE - 1] = '\0';

        header.recordCount++;

        return true;
    }

    // Reads a live record from a slot.
    // Returns false for deleted slots and invalid positions.
    bool readRecord(uint32_t index, Record& result) const {
        if (index >= header.recordCount) {
            return false;
        }

        if (records[index].id == EMPTY_RECORD_ID) {
            return false;
        }

        result = records[index];
        return true;
    }

    // Marks a slot as deleted without moving other records.
    bool deleteRecord(uint32_t index) {
        if (index >= header.recordCount) {
            return false;
        }

        if (records[index].id == EMPTY_RECORD_ID) {
            return false;
        }

        records[index].id = EMPTY_RECORD_ID;
        records[index].name[0] = '\0';

        return true;
    }

    // Returns the number of live records in this page.
    uint32_t getLiveRecordCount() const {
        uint32_t total = 0;

        for (uint32_t i = 0; i < header.recordCount; i++) {
            if (records[i].id != EMPTY_RECORD_ID) {
                total++;
            }
        }

        return total;
    }

    // Returns the number of slots that have been allocated.
    uint32_t getSlotCount() const {
        return header.recordCount;
    }

    // Returns whether this page has room for another new slot.
    bool hasFreeSlot() const {
        return header.recordCount < MAX_RECORDS;
    }
};

// Raw page representation used by DiskManager.
using PageBuffer = array<char, PAGE_SIZE>;

// Converts a page into its fixed-size byte representation.
inline PageBuffer serializePage(const Page& page) {
    PageBuffer buffer{};

    size_t headerSize = sizeof(PageHeader);

    size_t recordsSize =
        page.header.recordCount * sizeof(Record);

    memcpy(
        buffer.data(),
        &page.header,
        headerSize
    );

    memcpy(
        buffer.data() + headerSize,
        page.records,
        recordsSize
    );

    return buffer;
}

// Reconstructs a page from its byte representation.
inline bool deserializePage(
    const PageBuffer& buffer,
    Page& page
) {
    PageHeader header{};

    memcpy(
        &header,
        buffer.data(),
        sizeof(PageHeader)
    );

    if (header.recordCount > MAX_RECORDS) {
        return false;
    }

    page.header = header;

    memcpy(
        page.records,
        buffer.data() + sizeof(PageHeader),
        header.recordCount * sizeof(Record)
    );

    // Validate that every live record has a positive ID.
    for (uint32_t i = 0; i < header.recordCount; i++) {
        if (page.records[i].id < EMPTY_RECORD_ID) {
            return false;
        }
    }

    return true;
}
