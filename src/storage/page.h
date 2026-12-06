#pragma once
#include <bits/stdc++.h>

using namespace std;

static constexpr uint32_t PAGE_SIZE = 4096;
static constexpr uint32_t NAME_SIZE = 32;

struct Record {
    int id;
    char name[NAME_SIZE];
};

struct PageHeader {
    uint32_t recordCount;
};

static constexpr uint32_t RECORD_SIZE = sizeof(Record);

static constexpr uint32_t MAX_RECORDS =
    (PAGE_SIZE - sizeof(PageHeader)) / RECORD_SIZE;

struct Page {
    PageHeader header;
    Record records[MAX_RECORDS];

    Page() {
        header.recordCount = 0;
    }
    bool insertRecord(int id, const char* name) {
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

    // Read a record without modifying the page.
    bool readRecord(uint32_t index, Record& result) const {
        if (index >= header.recordCount) {
            return false;
        }

        result = records[index];
        return true;
    }
};

// This is used to convert a page to a raw byte array
// for DiskManager::writePage(uint32_t pageId, char* data)
using PageBuffer = array<char, PAGE_SIZE>;

inline PageBuffer serializePage(const Page& page) {
    PageBuffer buffer{};

    size_t headerSize = sizeof(PageHeader);
    size_t recordsSize =
        page.header.recordCount * sizeof(Record);

    memcpy(buffer.data(), &page.header, headerSize);

    memcpy(
        buffer.data() + headerSize,
        page.records,
        recordsSize
    );

    return buffer;
}

inline bool deserializePage(
    const PageBuffer& buffer,
    Page& page
) {
    PageHeader header;

    memcpy(&header, buffer.data(), sizeof(PageHeader));

    if (header.recordCount > MAX_RECORDS) {
        return false;
    }

    page.header = header;

    memcpy(
        page.records,
        buffer.data() + sizeof(PageHeader),
        header.recordCount * sizeof(Record)
    );

    return true;
}

