#pragma once
#include "Types.hpp"
#include <string>
#include <queue>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <atomic>
#include <fstream>
#include <vector>
#include <deque>
#include <sstream>

struct LogEntry {
    std::string timestamp;
    std::string user;
    std::string operation;
    std::string oldValue;
    std::string newValue;

    std::string format() const {
        std::ostringstream os;
        os << "[" << timestamp << "] user=" << user
           << " op=" << operation
           << " old=\"" << oldValue << "\" new=\"" << newValue << "\"";
        return os.str();
    }
};

// ============================================================
// Logger
// Asynchronous logging via a dedicated background "Logger Thread".
// Callers push LogEntry objects onto a producer-consumer queue
// (mutex + condition_variable, same pattern as the request pipeline)
// so logging never blocks the calling thread on disk I/O. The thread
// also keeps an in-memory ring buffer for fast `show-logs`.
// ============================================================
class Logger {
public:
    static Logger& instance() {
        static Logger lg;
        return lg;
    }

    void start(const std::string& filePath, size_t ringBufferSize = 2000) {
        filePath_ = filePath;
        ringCapacity_ = ringBufferSize;
        stop_ = false;
        worker_ = std::thread(&Logger::run, this);
    }

    void stop() {
        {
            std::lock_guard<std::mutex> g(mutex_);
            stop_ = true;
        }
        cv_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    void log(const std::string& user, const std::string& operation,
             const std::string& oldValue, const std::string& newValue) {
        LogEntry e{wallClockTimestamp(), user, operation, oldValue, newValue};
        {
            std::lock_guard<std::mutex> g(mutex_);
            queue_.push(e);
        }
        cv_.notify_one();
    }

    std::vector<LogEntry> recent(size_t n) const {
        std::lock_guard<std::mutex> g(ringMutex_);
        std::vector<LogEntry> out;
        size_t start = ring_.size() > n ? ring_.size() - n : 0;
        for (size_t i = start; i < ring_.size(); ++i) out.push_back(ring_[i]);
        return out;
    }

    ~Logger() { stop(); }

private:
    Logger() = default;

    void run() {
        std::ofstream ofs(filePath_, std::ios::app);
        while (true) {
            std::unique_lock<std::mutex> lk(mutex_);
            cv_.wait(lk, [this] { return stop_ || !queue_.empty(); });
            while (!queue_.empty()) {
                LogEntry e = queue_.front();
                queue_.pop();
                lk.unlock();
                if (ofs.is_open()) { ofs << e.format() << "\n"; ofs.flush(); }
                {
                    std::lock_guard<std::mutex> rg(ringMutex_);
                    ring_.push_back(e);
                    if (ring_.size() > ringCapacity_) ring_.pop_front();
                }
                lk.lock();
            }
            if (stop_ && queue_.empty()) break;
        }
    }

    std::string filePath_ = "logs/resourcesphere.log";
    size_t ringCapacity_ = 2000;
    std::queue<LogEntry> queue_;
    std::mutex mutex_;
    std::condition_variable cv_;
    std::thread worker_;
    std::atomic<bool> stop_{false};

    mutable std::mutex ringMutex_;
    std::deque<LogEntry> ring_;
};
