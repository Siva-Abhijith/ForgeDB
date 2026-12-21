
#include "transaction.h"

#include <stdexcept>

Transaction::Transaction(uint64_t transactionId)
    : transactionId(transactionId) {
    if (transactionId == 0) {
        throw std::invalid_argument(
            "Transaction ID cannot be zero"
        );
    }
}

uint64_t Transaction::getTransactionId() const {
    std::lock_guard<std::mutex> lock(mutex);
    return transactionId;
}

TransactionState Transaction::getState() const {
    std::lock_guard<std::mutex> lock(mutex);
    return state;
}

uint64_t Transaction::getLastLsn() const {
    std::lock_guard<std::mutex> lock(mutex);
    return lastLsn;
}

void Transaction::setLastLsn(uint64_t lsn) {
    std::lock_guard<std::mutex> lock(mutex);

    if (state != TransactionState::ACTIVE) {
        throw std::logic_error(
            "Cannot update LSN of an inactive transaction"
        );
    }

    if (lsn == 0 || lsn <= lastLsn) {
        throw std::invalid_argument(
            "Transaction LSN must increase"
        );
    }

    lastLsn = lsn;
}

void Transaction::commit() {
    std::lock_guard<std::mutex> lock(mutex);

    if (state != TransactionState::ACTIVE) {
        throw std::logic_error(
            "Transaction is not active"
        );
    }

    state = TransactionState::COMMITTED;
}

void Transaction::abort() {
    std::lock_guard<std::mutex> lock(mutex);

    if (state != TransactionState::ACTIVE) {
        throw std::logic_error(
            "Transaction is not active"
        );
    }

    state = TransactionState::ABORTED;
}
