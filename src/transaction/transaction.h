
#pragma once

#include <cstdint>
#include <mutex>

// Represents the lifecycle state of a transaction.
enum class TransactionState {
    ACTIVE,
    COMMITTED,
    ABORTED
};

class Transaction {
public:
    explicit Transaction(uint64_t transactionId);

    uint64_t getTransactionId() const;
    TransactionState getState() const;
    uint64_t getLastLsn() const;

    void setLastLsn(uint64_t lsn);

    void commit();
    void abort();

private:
    uint64_t transactionId;
    uint64_t lastLsn = 0;

    TransactionState state = TransactionState::ACTIVE;

    mutable std::mutex mutex;
};
