#pragma once
#include "RequestManager.hpp"
#include <thread>
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>

// ============================================================
// CleanupThread
// Periodically trims finished (RELEASED/CANCELLED/TIMED_OUT/ABORTED)
// requests out of RequestManager's in-memory ledger once it grows
// past a cap, so a long-running session doesn't leak memory. Logs
// and Metrics already captured everything that matters before a
// request is dropped here. Uses an interruptible condition-variable
// wait (not a plain sleep) so stop() returns immediately instead of
// blocking for up to a full interval.
// ============================================================
class CleanupThread {
public:
    explicit CleanupThread(RequestManager* rm) : rm_(rm) {}
    void start(int intervalMs = 10000, size_t maxKeep = 2000) {
        intervalMs_ = intervalMs; maxKeep_ = maxKeep;
        stop_ = false;
        worker_ = std::thread(&CleanupThread::run, this);
    }
    void stop() {
        {
            std::lock_guard<std::mutex> g(cvMutex_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    ~CleanupThread() { stop(); }

private:
    void run() {
        while (true) {
            std::unique_lock<std::mutex> lk(cvMutex_);
            if (cv_.wait_for(lk, std::chrono::milliseconds(intervalMs_), [this] { return stop_.load(); })) break;
            lk.unlock();
            rm_->cleanupFinished(maxKeep_);
        }
    }
    RequestManager* rm_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::mutex cvMutex_;
    std::condition_variable cv_;
    int intervalMs_ = 10000;
    size_t maxKeep_ = 2000;
};
