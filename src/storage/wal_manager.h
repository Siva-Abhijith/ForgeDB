#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "wal_record.h"

class WalManager {
public:
    explicit WalManager(const std::string& filename);
    virtual ~WalManager();

    WalManager(const WalManager&) = delete;
    WalManager& operator=(const WalManager&) = delete;

    uint64_t append(WalRecord record);
    uint64_t appendAndFlush(WalRecord record);

    // Make all appended WAL records durable.
    virtual void flush();

    // Make WAL records durable through the requested LSN.
    virtual void flushThrough(uint64_t lsn);

    std::vector<WalRecord> readAll() const;

    uint64_t getNextLsn() const;
    uint64_t getFileSize() const;

    // Highest LSN known to have been successfully flushed.
    uint64_t getDurableLsn() const;

private:
    std::string filename;
    int fileDescriptor = -1;

    mutable std::mutex mutex;

    uint64_t nextLsn = 1;
    uint64_t fileSize = 0;
    uint64_t durableLsn = 0;

    void initialize();

    void writeFullyAt(
        const uint8_t* data,
        uint64_t size,
        uint64_t offset
    ) const;

    void readFullyAt(
        uint8_t* data,
        uint64_t size,
        uint64_t offset
    ) const;
};