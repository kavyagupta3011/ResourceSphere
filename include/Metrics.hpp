#pragma once
#include <atomic>
#include <mutex>
#include <map>
#include <string>
#include <chrono>

// ============================================================
// Metrics
// Lightweight global counters/accumulators updated in-flight by
// every module (request pipeline, deadlock detector, scheduler...).
// AnalyticsManager (analytics/Metrics.cpp + show-analytics command)
// reads these to compute utilization %, averages and throughput
// without re-deriving history from the log file.
// ============================================================
class Metrics {
public:
    static Metrics& instance() {
        static Metrics m;
        return m;
    }

    std::atomic<long long> totalRequests{0};
    std::atomic<long long> completedRequests{0};
    std::atomic<long long> cancelledRequests{0};
    std::atomic<long long> timedOutRequests{0};
    std::atomic<long long> abortedRequests{0};
    std::atomic<long long> deadlocksDetected{0};
    std::atomic<long long> deadlocksRecovered{0};
    std::atomic<long long> unsafeRejections{0}; // Banker's algorithm refusals

    void addWaitTime(long long ms) {
        std::lock_guard<std::mutex> g(m_);
        totalWaitMs_ += ms; waitSamples_++;
    }
    void addTurnaroundTime(long long ms) {
        std::lock_guard<std::mutex> g(m_);
        totalTurnaroundMs_ += ms; turnaroundSamples_++;
    }
    void bumpUsage(int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        usageCount_[resourceId]++;
    }
    void bumpBusyMs(int resourceId, long long ms) {
        std::lock_guard<std::mutex> g(m_);
        busyMs_[resourceId] += ms;
    }

    double avgWaitMs() {
        std::lock_guard<std::mutex> g(m_);
        return waitSamples_ ? (double)totalWaitMs_ / waitSamples_ : 0.0;
    }
    double avgTurnaroundMs() {
        std::lock_guard<std::mutex> g(m_);
        return turnaroundSamples_ ? (double)totalTurnaroundMs_ / turnaroundSamples_ : 0.0;
    }
    std::map<int, long long> usageSnapshot() {
        std::lock_guard<std::mutex> g(m_);
        return usageCount_;
    }
    std::map<int, long long> busyMsSnapshot() {
        std::lock_guard<std::mutex> g(m_);
        return busyMs_;
    }
    long long startEpochMs() const { return startEpochMs_; }

private:
    Metrics() { startEpochMs_ = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count(); }
    std::mutex m_;
    long long totalWaitMs_ = 0; long long waitSamples_ = 0;
    long long totalTurnaroundMs_ = 0; long long turnaroundSamples_ = 0;
    std::map<int, long long> usageCount_;
    std::map<int, long long> busyMs_;
    long long startEpochMs_;
};
