
#include "recovery_manager.h"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {

constexpr size_t CLR_LSN_SIZE = sizeof(uint64_t);
constexpr size_t CLR_PAYLOAD_SIZE = CLR_LSN_SIZE + PAGE_SIZE;

std::vector<uint8_t> makeClrPayload(
    uint64_t originalLsn,
    const std::array<uint8_t, PAGE_SIZE>& image
) {
    if (originalLsn == 0) {
        throw std::invalid_argument("Cannot create a CLR for LSN zero");
    }

    std::vector<uint8_t> payload(CLR_PAYLOAD_SIZE);

    for (size_t i = 0; i < CLR_LSN_SIZE; ++i) {
        payload[i] = static_cast<uint8_t>(
            (originalLsn >> (i * 8)) & 0xFF
        );
    }

    std::copy(
        image.begin(),
        image.end(),
        payload.begin() + CLR_LSN_SIZE
    );

    return payload;
}

bool parseClrPayload(
    const std::vector<uint8_t>& payload,
    uint64_t& originalLsn,
    std::array<uint8_t, PAGE_SIZE>& image
) {
    if (payload.size() != CLR_PAYLOAD_SIZE) {
        return false;
    }

    originalLsn = 0;

    for (size_t i = 0; i < CLR_LSN_SIZE; ++i) {
        originalLsn |=
            static_cast<uint64_t>(payload[i]) << (i * 8);
    }

    if (originalLsn == 0) {
        return false;
    }

    std::copy(
        payload.begin() + CLR_LSN_SIZE,
        payload.end(),
        image.begin()
    );

    return true;
}

struct TransactionInfo {
    bool active = false;
    uint64_t lastLsn = 0;
};

} // namespace

RecoveryManager::RecoveryManager(
    WalManager& walManager,
    DiskManager& diskManager
)
    : walManager(walManager),
      diskManager(diskManager) {
}

void RecoveryManager::recover() {
    redoRecords();
    undoIncompleteTransactions();
    walManager.flush();
}

void RecoveryManager::redoRecords() {
    const std::vector<WalRecord> records = walManager.readAll();

    for (const WalRecord& record : records) {
        if (record.type == WalRecordType::UPDATE) {
            if (record.pageId == WAL_NO_PAGE_ID) {
                throw std::runtime_error(
                    "UPDATE record does not contain a valid page ID"
                );
            }

            WalPageUpdatePayload payload;
            std::string error;

            if (!deserializePageUpdatePayload(
                    record.payload,
                    payload,
                    &error)) {
                throw std::runtime_error(
                    "Cannot redo UPDATE record at LSN " +
                    std::to_string(record.lsn) + ": " + error
                );
            }

            diskManager.writePage(
                record.pageId,
                reinterpret_cast<const char*>(
                    payload.afterImage.data()
                )
            );
        }
        else if (record.type == WalRecordType::CLR) {
            if (record.pageId == WAL_NO_PAGE_ID) {
                throw std::runtime_error(
                    "CLR record does not contain a valid page ID"
                );
            }

            uint64_t originalLsn = 0;
            std::array<uint8_t, PAGE_SIZE> image{};

            if (!parseClrPayload(
                    record.payload,
                    originalLsn,
                    image)) {
                throw std::runtime_error(
                    "Malformed CLR record at LSN " +
                    std::to_string(record.lsn)
                );
            }

            diskManager.writePage(
                record.pageId,
                reinterpret_cast<const char*>(image.data())
            );
        }
    }
}

void RecoveryManager::undoIncompleteTransactions() {
    const std::vector<WalRecord> records = walManager.readAll();

    std::unordered_map<uint64_t, TransactionInfo> transactions;
    std::unordered_set<uint64_t> compensatedUpdates;

    // Identify incomplete transactions and their latest WAL records.
    for (const WalRecord& record : records) {
        if (record.transactionId == 0) {
            continue;
        }

        TransactionInfo& transaction =
            transactions[record.transactionId];

        transaction.lastLsn = record.lsn;

        switch (record.type) {
            case WalRecordType::BEGIN:
                transaction.active = true;
                break;

            case WalRecordType::COMMIT:
            case WalRecordType::ABORT:
                transaction.active = false;
                break;

            case WalRecordType::CLR: {
                uint64_t originalLsn = 0;
                std::array<uint8_t, PAGE_SIZE> image{};

                if (!parseClrPayload(
                        record.payload,
                        originalLsn,
                        image)) {
                    throw std::runtime_error(
                        "Malformed CLR record at LSN " +
                        std::to_string(record.lsn)
                    );
                }

                compensatedUpdates.insert(originalLsn);
                break;
            }

            default:
                break;
        }
    }

    // Collect UPDATE records belonging to incomplete transactions.
    std::vector<const WalRecord*> updatesToUndo;

    for (const WalRecord& record : records) {
        if (record.type != WalRecordType::UPDATE ||
            record.transactionId == 0) {
            continue;
        }

        auto transactionIt =
            transactions.find(record.transactionId);

        if (transactionIt == transactions.end() ||
            !transactionIt->second.active) {
            continue;
        }

        if (compensatedUpdates.count(record.lsn) != 0) {
            continue;
        }

        updatesToUndo.push_back(&record);
    }

    // Undo all transactions in global reverse WAL order.
    std::sort(
        updatesToUndo.begin(),
        updatesToUndo.end(),
        [](const WalRecord* left, const WalRecord* right) {
            return left->lsn > right->lsn;
        }
    );

    for (const WalRecord* update : updatesToUndo) {
        if (update->pageId == WAL_NO_PAGE_ID) {
            throw std::runtime_error(
                "Cannot undo UPDATE without a page ID"
            );
        }

        WalPageUpdatePayload payload;
        std::string error;

        if (!deserializePageUpdatePayload(
                update->payload,
                payload,
                &error)) {
            throw std::runtime_error(
                "Cannot undo UPDATE record at LSN " +
                std::to_string(update->lsn) + ": " + error
            );
        }

        TransactionInfo& transaction =
            transactions.at(update->transactionId);

        WalRecord clr;
        clr.type = WalRecordType::CLR;
        clr.transactionId = update->transactionId;
        clr.pageId = update->pageId;
        clr.previousLsn = transaction.lastLsn;
        clr.payload = makeClrPayload(
            update->lsn,
            payload.beforeImage
        );

        const uint64_t clrLsn = walManager.appendAndFlush(clr);
        transaction.lastLsn = clrLsn;

        diskManager.writePage(
            update->pageId,
            reinterpret_cast<const char*>(
                payload.beforeImage.data()
            )
        );

        compensatedUpdates.insert(update->lsn);
    }

    // All incomplete transactions have now been rolled back.
    for (auto& entry : transactions) {
        const uint64_t transactionId = entry.first;
        TransactionInfo& transaction = entry.second;

        if (!transaction.active) {
            continue;
        }

        WalRecord abortRecord;
        abortRecord.type = WalRecordType::ABORT;
        abortRecord.transactionId = transactionId;
        abortRecord.previousLsn = transaction.lastLsn;

        walManager.appendAndFlush(abortRecord);
        transaction.active = false;
    }
}
