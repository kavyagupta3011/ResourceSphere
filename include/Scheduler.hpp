#pragma once
#include "Types.hpp"
#include <vector>
#include <algorithm>
#include <atomic>

// Snapshot of a waiting request, enough info for any policy to order it.
struct WaitItem {
    long long requestId;
    int userId;
    int resourceId;
    int priority;       // user's current effective priority (post-aging)
    long long submitTimeMs;
    UserType userType;
};

// ============================================================
// Scheduler
// Implements all four scheduling policies the spec asks for, behind
// one switchable interface so `set-scheduler-policy` can swap
// strategies at runtime:
//   FCFS                -> sort by arrival time
//   PRIORITY            -> RequiredOnPriority > Faculty > PhD > Employee > Student
//   ROUND_ROBIN         -> rotates the service start-point every call,
//                          configurable quantum = how many requests one
//                          user's "turn" services before rotating again
//   MULTILEVEL_QUEUE    -> separate per-usertype levels, each level FCFS
//                          internally, levels serviced strictly by rank
// order() returns requestIds in the order WaitQueueManager/RequestManager
// should attempt to (re)allocate them.
// ============================================================
class Scheduler {
public:
    void setPolicy(SchedulingPolicy p) { policy_ = p; }
    SchedulingPolicy policy() const { return policy_; }
    void setQuantum(int q) { quantum_ = q; }
    int quantum() const { return quantum_; }

    std::vector<long long> order(std::vector<WaitItem> items) {
        switch (policy_) {
            case SchedulingPolicy::FCFS: return orderFcfs(items);
            case SchedulingPolicy::PRIORITY: return orderPriority(items);
            case SchedulingPolicy::ROUND_ROBIN: return orderRoundRobin(items);
            case SchedulingPolicy::MULTILEVEL_QUEUE: return orderMultilevel(items);
        }
        return orderFcfs(items);
    }

private:
    static int levelRank(UserType t) {
        switch (t) {
            case UserType::REQUIRED_ON_PRIORITY: return 5;
            case UserType::FACULTY: return 4;
            case UserType::PHD: return 3;
            case UserType::EMPLOYEE: return 2;
            case UserType::STUDENT: return 1;
            case UserType::ADMIN: return 6;
        }
        return 0;
    }

    std::vector<long long> orderFcfs(std::vector<WaitItem>& items) {
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) {
            return a.submitTimeMs < b.submitTimeMs;
        });
        std::vector<long long> out;
        for (auto& i : items) out.push_back(i.requestId);
        return out;
    }

    std::vector<long long> orderPriority(std::vector<WaitItem>& items) {
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) {
            if (a.priority != b.priority) return a.priority > b.priority;
            return a.submitTimeMs < b.submitTimeMs;
        });
        std::vector<long long> out;
        for (auto& i : items) out.push_back(i.requestId);
        return out;
    }

    std::vector<long long> orderMultilevel(std::vector<WaitItem>& items) {
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) {
            int la = levelRank(a.userType), lb = levelRank(b.userType);
            if (la != lb) return la > lb;
            return a.submitTimeMs < b.submitTimeMs;
        });
        std::vector<long long> out;
        for (auto& i : items) out.push_back(i.requestId);
        return out;
    }

    // Fairness rotation: distinct users (in earliest-arrival order) each
    // get a "turn" of up to `quantum_` of their own queued requests
    // serviced before moving to the next user; the start-user rotates
    // every call so no single early arriver permanently monopolises
    // first position. This adapts classic time-quantum Round Robin to a
    // resource-allocation queue rather than literal CPU time slicing.
    std::vector<long long> orderRoundRobin(std::vector<WaitItem>& items) {
        std::sort(items.begin(), items.end(), [](auto& a, auto& b) {
            return a.submitTimeMs < b.submitTimeMs;
        });
        std::vector<int> distinctUsers;
        for (auto& i : items) {
            if (std::find(distinctUsers.begin(), distinctUsers.end(), i.userId) == distinctUsers.end())
                distinctUsers.push_back(i.userId);
        }
        if (distinctUsers.empty()) return {};
        int n = (int)distinctUsers.size();
        int start = rrPointer_.fetch_add(1) % n;
        std::vector<long long> out;
        std::vector<bool> consumed(items.size(), false);
        bool any = true;
        while (any) {
            any = false;
            for (int k = 0; k < n; ++k) {
                int u = distinctUsers[(start + k) % n];
                int taken = 0;
                for (size_t idx = 0; idx < items.size() && taken < quantum_; ++idx) {
                    if (!consumed[idx] && items[idx].userId == u) {
                        consumed[idx] = true;
                        out.push_back(items[idx].requestId);
                        taken++;
                        any = true;
                    }
                }
            }
        }
        return out;
    }

    std::atomic<SchedulingPolicy> policy_{SchedulingPolicy::PRIORITY};
    int quantum_ = 1;
    std::atomic<int> rrPointer_{0};
};
