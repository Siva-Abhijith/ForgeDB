#pragma once

#include <cstddef>
#include <cstdint>

#include "disk_manager.h"
#include "wal_manager.h"

class RecoveryManager {
public:
    RecoveryManager(
        WalManager& walManager,
        DiskManager& diskManager
    );

    // Replays the WAL and rolls back transactions left active by a crash.
    void recover();

private:
    WalManager& walManager;
    DiskManager& diskManager;

    void redoRecords();
    void undoIncompleteTransactions();
};