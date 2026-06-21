#pragma once
#include "WaitQueueManager.hpp"
#include "UserManager.hpp"
#include <thread>
#include <set>
#include <atomic>
#include <chrono>
#include <mutex>
#include <condition_variable>

// ============================================================
// AgingManager
// Background thread implementing classic STARVATION PREVENTION via
// aging: every `intervalMs`, every user with at least one request
// sitting in the WaitQueueManager has their effective (boosted)
// priority increased by `step`, capped at `cap`. This guarantees a
// Student who has waited long enough will eventually outrank a
// freshly-arrived Faculty request, satisfying liveness even under
// strict Priority Scheduling. `show-priorities` reads the boosted
// value back out of UserManager. Uses an interruptible
// condition-variable wait so stop() returns immediately instead of
// blocking for up to a full interval.
// ============================================================
class AgingManager {
public:
    AgingManager(WaitQueueManager* wq, UserManager* um) : wq_(wq), um_(um) {}

    void start(int intervalMs = 3000, int step = 2, int cap = 100) {
        intervalMs_ = intervalMs; step_ = step; cap_ = cap;
        stop_ = false;
        worker_ = std::thread(&AgingManager::run, this);
    }
    void stop() {
        {
            std::lock_guard<std::mutex> g(cvMutex_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }
    ~AgingManager() { stop(); }

private:
    void run() {
        while (true) {
            std::unique_lock<std::mutex> lk(cvMutex_);
            if (cv_.wait_for(lk, std::chrono::milliseconds(intervalMs_), [this] { return stop_.load(); })) break;
            lk.unlock();
            auto waiting = wq_->all();
            std::set<int> seenUsers;
            for (auto& e : waiting) {
                if (seenUsers.count(e.request.userId)) continue;
                seenUsers.insert(e.request.userId);
                int newP = um_->bumpEffectivePriority(e.request.userId, step_, cap_);
                if (newP >= 0) {
                    // reflect the boost back onto every queued entry for this user
                    wq_->updatePriority(e.request.id, newP);
                }
            }
        }
    }

    WaitQueueManager* wq_;
    UserManager* um_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    std::mutex cvMutex_;
    std::condition_variable cv_;
    int intervalMs_ = 3000, step_ = 2, cap_ = 100;
};
