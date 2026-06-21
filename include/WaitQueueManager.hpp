#pragma once
#include "Scheduler.hpp"
#include "Models.hpp"
#include <map>
#include <mutex>
#include <optional>
#include <vector>
#include <algorithm>

// ============================================================
// WaitQueueManager
// Holds every Request currently in RequestStatus::WAITING. Backed by
// a simple map keyed by requestId (the canonical store) plus a
// Scheduler that produces a retry ORDER over that map's contents on
// demand -- this is what makes `show-wait-queue` reflect whichever
// policy is active (FCFS/Priority/RR/MLQ) and lets RequestManager's
// worker threads know who to retry first when a resource frees up.
// ============================================================
struct WaitQueueEntry {
    Request request;
    int priority;
    UserType userType;
};

class WaitQueueManager {
public:
    void setScheduler(Scheduler* s) { scheduler_ = s; }

    void add(const Request& r, int priority, UserType type) {
        std::lock_guard<std::mutex> g(m_);
        entries_[r.id] = WaitQueueEntry{r, priority, type};
    }

    void remove(long long requestId) {
        std::lock_guard<std::mutex> g(m_);
        entries_.erase(requestId);
    }

    bool contains(long long requestId) {
        std::lock_guard<std::mutex> g(m_);
        return entries_.count(requestId) > 0;
    }

    void updatePriority(long long requestId, int newPriority) {
        std::lock_guard<std::mutex> g(m_);
        auto it = entries_.find(requestId);
        if (it != entries_.end()) it->second.priority = newPriority;
    }

    // Ordered list of requestIds, per active scheduling policy.
    std::vector<long long> orderedQueue() {
        std::vector<WaitItem> items;
        {
            std::lock_guard<std::mutex> g(m_);
            for (auto& [id, e] : entries_) {
                items.push_back(WaitItem{
                    e.request.id, e.request.userId, e.request.resourceId,
                    e.priority,
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        e.request.submitTime.time_since_epoch()).count(),
                    e.userType
                });
            }
        }
        if (scheduler_) return scheduler_->order(items);
        std::sort(items.begin(), items.end(), [](auto& a, auto& b){ return a.submitTimeMs < b.submitTimeMs; });
        std::vector<long long> out;
        for (auto& i : items) out.push_back(i.requestId);
        return out;
    }

    std::vector<WaitQueueEntry> all() {
        std::lock_guard<std::mutex> g(m_);
        std::vector<WaitQueueEntry> out;
        for (auto& [id, e] : entries_) out.push_back(e);
        return out;
    }

    std::optional<WaitQueueEntry> get(long long requestId) {
        std::lock_guard<std::mutex> g(m_);
        auto it = entries_.find(requestId);
        if (it == entries_.end()) return std::nullopt;
        return it->second;
    }

    size_t size() {
        std::lock_guard<std::mutex> g(m_);
        return entries_.size();
    }

private:
    std::mutex m_;
    std::map<long long, WaitQueueEntry> entries_;
    Scheduler* scheduler_ = nullptr;
};
