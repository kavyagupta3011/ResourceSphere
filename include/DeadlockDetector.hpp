#pragma once
#include "ResourceAllocationGraph.hpp"
#include "RecoveryManager.hpp"
#include "Metrics.hpp"
#include <thread>
#include <atomic>
#include <chrono>
#include <functional>
#include <set>
#include <iostream>
#include <mutex>
#include <condition_variable>

// ============================================================
// DeadlockDetector
// Background thread that periodically (every `intervalMs`) scans the
// Resource Allocation Graph for cycles via DFS. On detection it
// increments Metrics::deadlocksDetected and, if auto-recovery is
// enabled, asks RecoveryManager to abort the lowest-priority request
// in the cycle, then increments deadlocksRecovered. `detect-deadlock`
// triggers an immediate one-off scan from the CLI thread. Uses an
// interruptible condition-variable wait so stop() returns immediately
// instead of blocking for up to a full interval.
// ============================================================
class DeadlockDetector {
public:
    void setPriorityLookup(std::function<int(int)> fn) { priorityLookup_ = fn; }
    void setAutoRecover(bool v) { autoRecover_ = v; }
    bool autoRecover() const { return autoRecover_; }

    // One-off scan, usable from any thread (CLI included).
    struct ScanResult {
        bool deadlockFound;
        std::vector<std::string> cyclePath;
        std::vector<int> cycleUsers;
    };

    ScanResult scanOnce() {
        auto [found, cycle] = ResourceAllocationGraph::instance().detectCycle();
        ScanResult r{found, cycle, {}};
        if (found) {
            for (auto& n : cycle) {
                if (!n.empty() && n[0] == 'U') r.cycleUsers.push_back(std::stoi(n.substr(1)));
            }
            Metrics::instance().deadlocksDetected++;
        }
        return r;
    }

    void start(int intervalMs = 4000) {
        intervalMs_ = intervalMs;
        stop_ = false;
        worker_ = std::thread(&DeadlockDetector::run, this);
    }
    void stop() {
        {
            std::lock_guard<std::mutex> g(cvMutex_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    ~DeadlockDetector() { stop(); }

private:
    void run() {
        while (true) {
            std::unique_lock<std::mutex> lk(cvMutex_);
            if (cv_.wait_for(lk, std::chrono::milliseconds(intervalMs_), [this] { return stop_.load(); })) break;
            lk.unlock();
            auto result = scanOnce();
            if (result.deadlockFound && autoRecover_ && priorityLookup_) {
                std::string msg = RecoveryManager::instance().abortLowestPriority(
                    result.cycleUsers, priorityLookup_);
                Metrics::instance().deadlocksRecovered++;
                std::cout << "\n[deadlock-detector] cycle found -> auto-recovery: " << msg << "\n> " << std::flush;
            }
        }
    }

    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> autoRecover_{false};
    std::mutex cvMutex_;
    std::condition_variable cv_;
    int intervalMs_ = 4000;
    std::function<int(int)> priorityLookup_;
};
