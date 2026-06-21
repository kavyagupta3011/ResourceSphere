#pragma once
#include <vector>
#include <queue>
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <future>
#include <atomic>

// ============================================================
// ThreadPool
// Generic worker pool implementing the Producer-Consumer pattern:
// producers (CLI commands like request-resource) push std::function
// tasks onto a shared queue; N consumer threads block on a
// condition_variable until work appears, then pop and execute.
// Used both as the request-execution engine and as the home for
// "background threads" described in the spec (deadlock detector,
// timeout manager, aging manager, cleanup, logger all run their own
// dedicated long-lived threads, separate from this pool, since they
// are periodic services rather than one-shot tasks).
// ============================================================
class ThreadPool {
public:
    explicit ThreadPool(size_t numThreads) {
        for (size_t i = 0; i < numThreads; ++i) {
            workers_.emplace_back([this] { workerLoop(); });
        }
    }

    ~ThreadPool() { shutdown(); }

    void submit(std::function<void()> task) {
        {
            std::lock_guard<std::mutex> g(mutex_);
            tasks_.push(std::move(task));
        }
        cv_.notify_one();
    }

    void shutdown() {
        {
            std::lock_guard<std::mutex> g(mutex_);
            if (stopped_) return;
            stopped_ = true;
        }
        cv_.notify_all();
        for (auto& t : workers_) if (t.joinable()) t.join();
    }

    size_t pendingTasks() {
        std::lock_guard<std::mutex> g(mutex_);
        return tasks_.size();
    }

    size_t threadCount() const { return workers_.size(); }

private:
    void workerLoop() {
        while (true) {
            std::function<void()> task;
            {
                std::unique_lock<std::mutex> lk(mutex_);
                cv_.wait(lk, [this] { return stopped_ || !tasks_.empty(); });
                if (stopped_ && tasks_.empty()) return;
                task = std::move(tasks_.front());
                tasks_.pop();
            }
            task();
        }
    }

    std::vector<std::thread> workers_;
    std::queue<std::function<void()>> tasks_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> stopped_{false};
};
