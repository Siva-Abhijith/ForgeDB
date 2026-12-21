
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/wal_record.h"

namespace {

int passed = 0;
int failed = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void runTest(const std::string& name, void (*test)()) {
    try {
        test();
        passed++;
        std::cout << "[PASS] " << name << '\n';
    } catch (const std::exception& error) {
        failed++;
        std::cout << "[FAIL] " << name << ": "
                  << error.what() << '\n';
    }
}

void testBeginRecordSerialization() {
    WalRecord original;
    original.type = WalRecordType::BEGIN;
    original.lsn = 100;
    original.transactionId = 42;
    original.pageId = WAL_NO_PAGE_ID;
    original.previousLsn = 0;

    std::vector<uint8_t> bytes = serializeWalRecord(original);

    WalRecord decoded;
    std::string error;

    check(
        deserializeWalRecord(bytes.data(), bytes.size(), decoded, &error),
        "BEGIN record could not be decoded: " + error
    );

    check(decoded.type == original.type, "Record type mismatch");
    check(decoded.lsn == original.lsn, "LSN mismatch");
    check(
        decoded.transactionId == original.transactionId,
        "Transaction ID mismatch"
    );
    check(decoded.pageId == original.pageId, "Page ID mismatch");
    check(
        decoded.previousLsn == original.previousLsn,
        "Previous LSN mismatch"
    );
}

void testUpdateRecordPayload() {
    WalRecord original;
    original.type = WalRecordType::UPDATE;
    original.lsn = 200;
    original.transactionId = 77;
    original.pageId = 12;
    original.previousLsn = 150;
    original.payload = {10, 20, 30, 40, 50};

    std::vector<uint8_t> bytes = serializeWalRecord(original);

    WalRecord decoded;

    check(
        deserializeWalRecord(bytes.data(), bytes.size(), decoded),
        "UPDATE record could not be decoded"
    );

    check(
        decoded.payload == original.payload,
        "UPDATE payload mismatch"
    );
}

void testEmptyPayload() {
    WalRecord original;
    original.type = WalRecordType::COMMIT;
    original.lsn = 300;
    original.transactionId = 88;

    std::vector<uint8_t> bytes = serializeWalRecord(original);

    WalRecord decoded;

    check(
        deserializeWalRecord(bytes.data(), bytes.size(), decoded),
        "Empty-payload record could not be decoded"
    );

    check(decoded.payload.empty(), "Expected an empty payload");
}

void testChecksumValidation() {
    WalRecord original;
    original.type = WalRecordType::UPDATE;
    original.lsn = 400;
    original.transactionId = 99;
    original.payload = {1, 2, 3, 4};

    std::vector<uint8_t> bytes = serializeWalRecord(original);

    // Corrupt a payload byte without updating the checksum.
    bytes.back() ^= 0xFF;

    WalRecord decoded;
    std::string error;

    check(
        !deserializeWalRecord(bytes.data(), bytes.size(), decoded, &error),
        "Corrupted record passed checksum validation"
    );

    check(
        error == "WAL record checksum mismatch",
        "Unexpected corruption error"
    );
}

void testInvalidMagic() {
    WalRecord original;
    std::vector<uint8_t> bytes = serializeWalRecord(original);

    bytes[0] ^= 0xFF;

    WalRecord decoded;

    check(
        !deserializeWalRecord(bytes.data(), bytes.size(), decoded),
        "Invalid magic was accepted"
    );
}

void testUnsupportedVersion() {
    WalRecord original;
    std::vector<uint8_t> bytes = serializeWalRecord(original);

    // Change version and recompute checksum.
    bytes[4] = 99;
    bytes[5] = 0;

    uint32_t checksum = calculateWalChecksum(
        bytes.data(),
        bytes.size()
    );

    for (int i = 0; i < 4; i++) {
        bytes[40 + i] =
            static_cast<uint8_t>(checksum >> (i * 8));
    }

    WalRecord decoded;

    check(
        !deserializeWalRecord(bytes.data(), bytes.size(), decoded),
        "Unsupported WAL version was accepted"
    );
}

void testTruncatedRecord() {
    WalRecord original;
    original.type = WalRecordType::UPDATE;
    original.payload = {1, 2, 3, 4, 5};

    std::vector<uint8_t> bytes = serializeWalRecord(original);

    bytes.pop_back();

    WalRecord decoded;

    check(
        !deserializeWalRecord(bytes.data(), bytes.size(), decoded),
        "Truncated WAL record was accepted"
    );
}

void testInvalidRecordType() {
    WalRecord original;
    original.type = static_cast<WalRecordType>(999);

    bool rejected = false;

    try {
        serializeWalRecord(original);
    } catch (const std::invalid_argument&) {
        rejected = true;
    }

    check(rejected, "Invalid record type was accepted");
}

void testOversizedPayload() {
    WalRecord original;
    original.type = WalRecordType::UPDATE;
    original.payload.resize(
        static_cast<size_t>(WAL_MAX_PAYLOAD_SIZE) + 1
    );

    bool rejected = false;

    try {
        serializeWalRecord(original);
    } catch (const std::length_error&) {
        rejected = true;
    }

    check(rejected, "Oversized payload was accepted");
}

void testFailedDecodePreservesExistingRecord() {
    WalRecord original;
    original.type = WalRecordType::BEGIN;
    original.lsn = 1234;
    original.transactionId = 5678;

    std::vector<uint8_t> bytes = serializeWalRecord(original);
    bytes[0] ^= 0xFF;

    WalRecord existing;
    existing.type = WalRecordType::COMMIT;
    existing.lsn = 999;
    existing.transactionId = 111;

    bool decoded = deserializeWalRecord(
        bytes.data(),
        bytes.size(),
        existing
    );

    check(!decoded, "Corrupted record was accepted");

    check(
        existing.type == WalRecordType::COMMIT &&
        existing.lsn == 999 &&
        existing.transactionId == 111,
        "Failed decoding modified the existing record"
    );
}

// Verify that serialization produces exactly two page images.
void testPageUpdatePayloadSize() {
    WalPageUpdatePayload payload;

    std::vector<uint8_t> bytes =
        serializePageUpdatePayload(payload);

    check(
        bytes.size() == WAL_PAGE_IMAGE_SIZE * 2,
        "Page update payload must contain exactly 8192 bytes"
    );
}

// Verify that the before-image is stored first.
void testBeforeImageSerialization() {
    WalPageUpdatePayload payload;

    for (size_t i = 0; i < WAL_PAGE_IMAGE_SIZE; i++) {
        payload.beforeImage[i] = static_cast<uint8_t>(i % 256);
    }

    std::vector<uint8_t> bytes =
        serializePageUpdatePayload(payload);

    for (size_t i = 0; i < WAL_PAGE_IMAGE_SIZE; i++) {
        check(
            bytes[i] == payload.beforeImage[i],
            "Before-image serialization mismatch"
        );
    }
}

// Verify that the after-image follows the before-image.
void testAfterImageSerialization() {
    WalPageUpdatePayload payload;

    for (size_t i = 0; i < WAL_PAGE_IMAGE_SIZE; i++) {
        payload.afterImage[i] =
            static_cast<uint8_t>((i + 73) % 256);
    }

    std::vector<uint8_t> bytes =
        serializePageUpdatePayload(payload);

    for (size_t i = 0; i < WAL_PAGE_IMAGE_SIZE; i++) {
        check(
            bytes[WAL_PAGE_IMAGE_SIZE + i] ==
                payload.afterImage[i],
            "After-image serialization mismatch"
        );
    }
}

// Verify that both images survive a complete encode/decode cycle.
void testPageUpdatePayloadRoundTrip() {
    WalPageUpdatePayload original;

    for (size_t i = 0; i < WAL_PAGE_IMAGE_SIZE; i++) {
        original.beforeImage[i] =
            static_cast<uint8_t>((i * 3) % 256);

        original.afterImage[i] =
            static_cast<uint8_t>((i * 7 + 11) % 256);
    }

    std::vector<uint8_t> bytes =
        serializePageUpdatePayload(original);

    WalPageUpdatePayload decoded;
    std::string error;

    check(
        deserializePageUpdatePayload(bytes, decoded, &error),
        "Page update payload could not be decoded: " + error
    );

    check(
        decoded.beforeImage == original.beforeImage,
        "Decoded before-image mismatch"
    );

    check(
        decoded.afterImage == original.afterImage,
        "Decoded after-image mismatch"
    );
}

// Reject payloads that contain only one page image.
void testInvalidPageUpdatePayloadSize() {
    std::vector<uint8_t> bytes(WAL_PAGE_IMAGE_SIZE, 1);

    WalPageUpdatePayload decoded;
    std::string error;

    check(
        !deserializePageUpdatePayload(bytes, decoded, &error),
        "Payload containing only one page image was accepted"
    );

    check(
        error == "Page update payload must contain exactly two page images",
        "Unexpected invalid payload error"
    );
}

// Reject payloads with extra bytes.
void testOversizedPageUpdatePayload() {
    std::vector<uint8_t> bytes(
        WAL_PAGE_IMAGE_SIZE * 2 + 1,
        1
    );

    WalPageUpdatePayload decoded;

    check(
        !deserializePageUpdatePayload(bytes, decoded),
        "Oversized page update payload was accepted"
    );
}

// Failed decoding must not partially modify the caller's object.
void testFailedPageUpdateDecodePreservesExistingPayload() {
    WalPageUpdatePayload existing;

    existing.beforeImage.fill(10);
    existing.afterImage.fill(20);

    WalPageUpdatePayload expected = existing;

    std::vector<uint8_t> invalidPayload(
        WAL_PAGE_IMAGE_SIZE,
        99
    );

    std::string error;

    bool decoded = deserializePageUpdatePayload(
        invalidPayload,
        existing,
        &error
    );

    check(!decoded, "Invalid page update payload was accepted");

    check(
        existing.beforeImage == expected.beforeImage &&
        existing.afterImage == expected.afterImage,
        "Failed decoding modified the existing page images"
    );
}

} // namespace

int main() {
    runTest("BEGIN record serialization", testBeginRecordSerialization);
    runTest("UPDATE record payload", testUpdateRecordPayload);
    runTest("Empty payload", testEmptyPayload);
    runTest("Checksum validation", testChecksumValidation);
    runTest("Invalid magic", testInvalidMagic);
    runTest("Unsupported version", testUnsupportedVersion);
    runTest("Truncated record", testTruncatedRecord);
    runTest("Invalid record type", testInvalidRecordType);
    runTest("Oversized payload", testOversizedPayload);
    runTest(
        "Failed decode preserves existing record",
        testFailedDecodePreservesExistingRecord
    );

    runTest("Page update payload size", testPageUpdatePayloadSize);
    runTest("Before-image serialization", testBeforeImageSerialization);
    runTest("After-image serialization", testAfterImageSerialization);
    runTest("Page update payload round trip", testPageUpdatePayloadRoundTrip);
    runTest(
        "Invalid page update payload size",
        testInvalidPageUpdatePayloadSize
    );
    runTest(
        "Oversized page update payload",
        testOversizedPageUpdatePayload
    );
    runTest(
        "Failed page update decode preserves existing payload",
        testFailedPageUpdateDecodePreservesExistingPayload
    );

    std::cout << "\n-----------------------------\n";
    std::cout << "Passed: " << passed << '\n';
    std::cout << "Failed: " << failed << '\n';
    std::cout << "-----------------------------\n";

    return failed == 0 ? 0 : 1;
}
