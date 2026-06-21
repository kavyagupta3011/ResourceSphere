#pragma once
#include <map>
#include <vector>
#include <mutex>
#include <set>
#include <optional>

// ============================================================
// BankersAlgorithm
// Classic deadlock-AVOIDANCE module (distinct from the deadlock
// DETECTION module). Maintains, per resource type/instance pool:
//   Available[resource]
//   Allocation[user][resource]
//   Max[user][resource]          (worst-case claim)
//   Need[user][resource] = Max - Allocation
//
// Every allocation attempt is evaluated with the standard Safety
// Algorithm before being committed. If granting the request would
// leave the system in an unsafe state, the request is rejected (the
// caller is responsible for parking it in the wait queue) and no
// state is mutated. This is what gives ResourceSphere genuine
// deadlock AVOIDANCE, on top of the separate detection/recovery
// module which handles deadlocks that occur because a user is also
// allowed to take resources outside Banker's control (e.g. via
// admin override) or because the operator disables avoidance.
// ============================================================
class BankersAlgorithm {
public:
    static BankersAlgorithm& instance() {
        static BankersAlgorithm b;
        return b;
    }

    void registerResource(int resourceId, int totalInstances) {
        std::lock_guard<std::mutex> g(m_);
        available_[resourceId] = totalInstances;
        total_[resourceId] = totalInstances;
        knownResources_.insert(resourceId);
    }

    void removeResource(int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        available_.erase(resourceId);
        total_.erase(resourceId);
        knownResources_.erase(resourceId);
        for (auto& [u, row] : allocation_) row.erase(resourceId);
        for (auto& [u, row] : max_) row.erase(resourceId);
    }

    void resizeResource(int resourceId, int newTotal) {
        std::lock_guard<std::mutex> g(m_);
        int delta = newTotal - total_[resourceId];
        total_[resourceId] = newTotal;
        available_[resourceId] += delta;
    }

    // Ensures user has a max claim registered for this resource; if
    // absent, defaults the worst-case claim to the resource's full
    // capacity (a conservative assumption that still keeps the
    // safety algorithm meaningful without requiring a separate
    // "declare max claim" step from the CLI operator).
    void ensureMaxClaim(int userId, int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        knownUsers_.insert(userId);
        auto& row = max_[userId];
        if (row.find(resourceId) == row.end()) {
            row[resourceId] = total_.count(resourceId) ? total_[resourceId] : 0;
        }
        allocation_[userId][resourceId] += 0; // ensure key exists
    }

    void setMaxClaim(int userId, int resourceId, int maxInstances) {
        std::lock_guard<std::mutex> g(m_);
        knownUsers_.insert(userId);
        max_[userId][resourceId] = maxInstances;
    }

    // Attempts to grant `instances` of `resourceId` to `userId`.
    // Returns true and commits state iff the resulting state is safe.
    bool requestAllocation(int userId, int resourceId, int instances) {
        std::lock_guard<std::mutex> g(m_);
        int need = needLocked(userId, resourceId);
        if (instances > need) return false;          // claim violation
        if (instances > available_[resourceId]) return false; // not enough free

        // Tentative apply
        available_[resourceId] -= instances;
        allocation_[userId][resourceId] += instances;

        bool safe = isSafeLocked().first;
        if (!safe) {
            // rollback
            available_[resourceId] += instances;
            allocation_[userId][resourceId] -= instances;
            return false;
        }
        return true;
    }

    void release(int userId, int resourceId, int instances) {
        std::lock_guard<std::mutex> g(m_);
        allocation_[userId][resourceId] -= instances;
        if (allocation_[userId][resourceId] < 0) allocation_[userId][resourceId] = 0;
        available_[resourceId] += instances;
    }

    // Safety algorithm over current committed state (no pending request).
    // Returns {isSafe, sequence of userIds}.
    std::pair<bool, std::vector<int>> isSafe() {
        std::lock_guard<std::mutex> g(m_);
        return isSafeLocked();
    }

    int available(int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        return available_.count(resourceId) ? available_[resourceId] : 0;
    }

    std::map<int, int> availableVector() {
        std::lock_guard<std::mutex> g(m_);
        return available_;
    }

    int allocationOf(int userId, int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        auto it = allocation_.find(userId);
        if (it == allocation_.end()) return 0;
        auto jt = it->second.find(resourceId);
        return jt == it->second.end() ? 0 : jt->second;
    }

    std::map<int, std::map<int, int>> allocationMatrix() {
        std::lock_guard<std::mutex> g(m_);
        return allocation_;
    }

    std::map<int, std::map<int, int>> needMatrix() {
        std::lock_guard<std::mutex> g(m_);
        std::map<int, std::map<int, int>> out;
        for (int u : knownUsers_)
            for (int r : knownResources_)
                out[u][r] = needLocked(u, r);
        return out;
    }

    std::map<int, std::map<int, int>> maxMatrix() {
        std::lock_guard<std::mutex> g(m_);
        return max_;
    }

    std::set<int> knownUsers() {
        std::lock_guard<std::mutex> g(m_);
        return knownUsers_;
    }

    std::set<int> knownResources() {
        std::lock_guard<std::mutex> g(m_);
        return knownResources_;
    }

private:
    BankersAlgorithm() = default;

    int needLocked(int userId, int resourceId) const {
        int mx = 0, al = 0;
        auto mit = max_.find(userId);
        if (mit != max_.end()) {
            auto it = mit->second.find(resourceId);
            if (it != mit->second.end()) mx = it->second;
        }
        auto ait = allocation_.find(userId);
        if (ait != allocation_.end()) {
            auto it = ait->second.find(resourceId);
            if (it != ait->second.end()) al = it->second;
        }
        return mx - al;
    }

    std::pair<bool, std::vector<int>> isSafeLocked() const {
        std::map<int, int> work = available_;
        std::map<int, bool> finish;
        for (int u : knownUsers_) finish[u] = false;

        std::vector<int> sequence;
        size_t finishedCount = 0;
        size_t totalUsers = knownUsers_.size();

        while (finishedCount < totalUsers) {
            bool progressed = false;
            for (int u : knownUsers_) {
                if (finish[u]) continue;
                bool canProceed = true;
                for (int r : knownResources_) {
                    if (needLocked(u, r) > (work.count(r) ? work[r] : 0)) {
                        canProceed = false;
                        break;
                    }
                }
                if (canProceed) {
                    auto ait = allocation_.find(u);
                    if (ait != allocation_.end()) {
                        for (auto& [r, amt] : ait->second) work[r] += amt;
                    }
                    finish[u] = true;
                    sequence.push_back(u);
                    finishedCount++;
                    progressed = true;
                }
            }
            if (!progressed) break;
        }
        bool safe = (finishedCount == totalUsers);
        return {safe, sequence};
    }

    mutable std::mutex m_;
    std::map<int, int> available_;
    std::map<int, int> total_;
    std::map<int, std::map<int, int>> allocation_; // [user][resource]
    std::map<int, std::map<int, int>> max_;        // [user][resource]
    std::set<int> knownUsers_;
    std::set<int> knownResources_;
};
