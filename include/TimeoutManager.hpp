#pragma once
#include "RequestManager.hpp"
#include <thread>
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>

// ============================================================
// TimeoutManager
// Background thread (its own dedicated std::thread, separate from
// the ThreadPool's worker threads) that periodically calls
// RequestManager::scanTimeoutsAndReservations(), which:
//   - auto-releases ALLOCATED requests whose timeoutSeconds elapsed
//     (set-timeout / enable-auto-release control this)
//   - activates RESERVED requests whose reservation start time
//     has arrived, feeding them back into the normal admission path
// Uses an interruptible condition-variable wait so stop() returns
// immediately instead of blocking for up to a full interval.
// ============================================================
class TimeoutManager {
public:
    explicit TimeoutManager(RequestManager* rm) : rm_(rm) {}

    void start(int intervalMs = 1000) {
        intervalMs_ = intervalMs;
        stop_ = false;
        worker_ = std::thread(&TimeoutManager::run, this);
    }
    void stop() {
        {
            std::lock_guard<std::mutex> g(cvMutex_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    ~TimeoutManager() { stop(); }

private:
    void run() {
        while (true) {
            std::unique_lock<std::mutex> lk(cvMutex_);
            if (cv_.wait_for(lk, std::chrono::milliseconds(intervalMs_), [this] { return stop_.load(); })) break;
            lk.unlock();
            rm_->scanTimeoutsAndReservations();
        }
    }
    RequestManager* rm_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::mutex cvMutex_;
    std::condition_variable cv_;
    int intervalMs_ = 1000;
};
