
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>

#include <sys/stat.h>

#include "storage/database_file_header.h"
#include "storage/disk_manager.h"

namespace {

int testsPassed = 0;
int testsFailed = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void runTest(const std::string& name, void (*test)()) {
    try {
        test();
        testsPassed++;
        std::cout << "[PASS] " << name << '\n';
    } catch (const std::exception& error) {
        testsFailed++;
        std::cout << "[FAIL] " << name
                  << ": " << error.what() << '\n';
    }
}

void removeTestFile(const std::string& filename) {
    std::remove(filename.c_str());
}

void testHeaderSerialization() {
    DatabaseFileHeader original;
    original.databaseId = generateDatabaseId();

    PageBuffer buffer{};
    serializeDatabaseFileHeader(original, buffer.data());

    DatabaseFileHeader decoded;

    check(
        deserializeDatabaseFileHeader(buffer.data(), decoded),
        "Valid header could not be decoded"
    );

    check(
        decoded.formatVersion == DATABASE_FILE_FORMAT_VERSION,
        "Format version mismatch"
    );

    check(
        decoded.pageSize == PAGE_SIZE,
        "Page size mismatch"
    );

    check(
        decoded.databaseId == original.databaseId,
        "Database ID mismatch"
    );
}

void testChecksumValidation() {
    DatabaseFileHeader header;
    header.databaseId = generateDatabaseId();

    PageBuffer buffer{};
    serializeDatabaseFileHeader(header, buffer.data());

    // Change a header byte without updating its checksum.
    buffer[20] ^= 0x01;

    DatabaseFileHeader decoded;

    check(
        !deserializeDatabaseFileHeader(buffer.data(), decoded),
        "Corrupted header passed checksum validation"
    );
}

void testUnsupportedVersion() {
    DatabaseFileHeader header;
    header.databaseId = generateDatabaseId();

    PageBuffer buffer{};
    serializeDatabaseFileHeader(header, buffer.data());

    // Change the version and recompute the checksum.
    writeHeaderUint32(buffer.data(), 8, 99);

    uint32_t checksum = calculateHeaderChecksum(buffer.data());
    writeHeaderUint32(buffer.data(), 36, checksum);

    DatabaseFileHeader decoded;

    check(
        !deserializeDatabaseFileHeader(buffer.data(), decoded),
        "Unsupported version was accepted"
    );
}

void testNewDatabaseCreation() {
    const std::string filename = "header_creation_test.fdb";
    removeTestFile(filename);

    {
        DiskManager disk(filename);

        check(
            disk.getPageCount() == 0,
            "New database should contain zero logical pages"
        );

        check(
            disk.getDatabaseId() != std::array<uint8_t, 16>{},
            "Database ID should not be empty"
        );
    }

    removeTestFile(filename);
}

void testLogicalPageAddressing() {
    const std::string filename = "header_page_addressing_test.fdb";
    removeTestFile(filename);

    PageBuffer writtenPage{};
    PageBuffer readPage{};

    std::memset(writtenPage.data(), 'A', PAGE_SIZE);

    {
        DiskManager disk(filename);

        disk.writePage(0, writtenPage.data());

        check(
            disk.getPageCount() == 1,
            "Logical page count should be one"
        );

        disk.readPage(0, readPage.data());

        check(
            writtenPage == readPage,
            "Logical page zero was not read correctly"
        );
    }

    struct stat fileInfo {};

    check(
        stat(filename.c_str(), &fileInfo) == 0,
        "Could not inspect database file"
    );

    check(
        fileInfo.st_size == static_cast<off_t>(PAGE_SIZE * 2),
        "Physical file should contain header plus one data page"
    );

    removeTestFile(filename);
}

void testDatabaseReopen() {
    const std::string filename = "header_reopen_test.fdb";
    removeTestFile(filename);

    std::array<uint8_t, 16> originalId{};

    {
        DiskManager disk(filename);
        originalId = disk.getDatabaseId();
    }

    {
        DiskManager disk(filename);

        check(
            disk.getDatabaseId() == originalId,
            "Database ID changed after reopening"
        );
    }

    removeTestFile(filename);
}

void testLegacyDatabaseRejection() {
    const std::string filename = "header_legacy_test.fdb";
    removeTestFile(filename);

    // Simulate an old database containing a raw data page.
    {
        std::ofstream file(filename, std::ios::binary);

        check(
            file.good(),
            "Could not create legacy test file"
        );

        PageBuffer oldPage{};
        std::memset(oldPage.data(), 'L', PAGE_SIZE);

        file.write(
            oldPage.data(),
            static_cast<std::streamsize>(PAGE_SIZE)
        );
    }

    bool rejected = false;

    try {
        DiskManager disk(filename);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    check(
        rejected,
        "Legacy database file was not rejected"
    );

    removeTestFile(filename);
}

void testTruncatedHeaderRejection() {
    const std::string filename = "header_truncated_test.fdb";
    removeTestFile(filename);

    {
        std::ofstream file(filename, std::ios::binary);
        file << "FORGEDB1";
    }

    bool rejected = false;

    try {
        DiskManager disk(filename);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    check(
        rejected,
        "Truncated database file was not rejected"
    );

    removeTestFile(filename);
}

void testCorruptedDatabaseHeaderRejection() {
    const std::string filename = "header_corrupted_test.fdb";
    removeTestFile(filename);

    {
        DiskManager disk(filename);
    }

    // Corrupt the stored header directly.
    {
        std::fstream file(
            filename,
            std::ios::binary | std::ios::in | std::ios::out
        );

        check(
            file.good(),
            "Could not reopen database file"
        );

        file.seekp(20);
        char corruptedByte = 'X';
        file.write(&corruptedByte, 1);
    }

    bool rejected = false;

    try {
        DiskManager disk(filename);
    } catch (const std::runtime_error&) {
        rejected = true;
    }

    check(
        rejected,
        "Corrupted database header was accepted"
    );

    removeTestFile(filename);
}

} // namespace

int main() {
    runTest("Header serialization", testHeaderSerialization);
    runTest("Checksum validation", testChecksumValidation);
    runTest("Unsupported version rejection", testUnsupportedVersion);
    runTest("New database creation", testNewDatabaseCreation);
    runTest("Logical page addressing", testLogicalPageAddressing);
    runTest("Database reopen", testDatabaseReopen);
    runTest("Legacy database rejection", testLegacyDatabaseRejection);
    runTest("Truncated header rejection", testTruncatedHeaderRejection);
    runTest("Corrupted header rejection", testCorruptedDatabaseHeaderRejection);

    std::cout << "\n-----------------------------\n";
    std::cout << "Passed: " << testsPassed << '\n';
    std::cout << "Failed: " << testsFailed << '\n';
    std::cout << "-----------------------------\n";

    return testsFailed == 0 ? 0 : 1;
}
