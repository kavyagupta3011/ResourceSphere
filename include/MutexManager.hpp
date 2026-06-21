#pragma once
#include <mutex>
#include <map>
#include <string>
#include <memory>

// ============================================================
// MutexManager
// Centralised registry of named std::mutex objects. Demonstrates
// classic critical-section protection (std::mutex + std::lock_guard)
// for allocation bookkeeping, release bookkeeping and queue updates.
// Each logical critical section gets its own named mutex so unrelated
// resources don't serialize against each other.
// ============================================================
class MutexManager {
public:
    static MutexManager& instance() {
        static MutexManager mgr;
        return mgr;
    }

    std::mutex& get(const std::string& key) {
        std::lock_guard<std::mutex> g(registryMutex_);
        auto it = mutexes_.find(key);
        if (it == mutexes_.end()) {
            auto inserted = mutexes_.emplace(key, std::make_unique<std::mutex>());
            return *inserted.first->second;
        }
        return *it->second;
    }

    // Global ledger lock: guards Banker's-algorithm matrices and the
    // resource-allocation-graph during allocation/release transactions
    // so the two structures never observe an inconsistent intermediate
    // state from another thread.
    std::mutex& ledgerMutex() { return ledgerMutex_; }

private:
    MutexManager() = default;
    std::mutex registryMutex_;
    std::map<std::string, std::unique_ptr<std::mutex>> mutexes_;
    std::mutex ledgerMutex_;
};
