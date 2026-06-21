#pragma once
#include <functional>
#include <vector>
#include <string>
#include <optional>

// ============================================================
// RecoveryManager
// Strategies for breaking a deadlock once DeadlockDetector finds a
// cycle in the Resource Allocation Graph:
//   - Abort lowest-priority request involved in the cycle
//   - Preemption: forcibly take a resource from a low-priority holder
//   - Rollback: undo a tentative allocation
//   - Retry later: park the request back on the wait queue
//   - Admin override: force-grant ignoring Banker's safety check
//
// Decoupled from RequestManager via injected callbacks so the
// deadlock/ module never needs to #include the threadpool/ module
// (keeps the dependency graph acyclic, mirroring real OS kernel
// module layering).
// ============================================================
class RecoveryManager {
public:
    using AbortFn      = std::function<bool(int userId)>;            // abort that user's active+waiting requests
    using PreemptFn    = std::function<bool(int userId, int resourceId)>; // forcibly release resource from user
    using RetryFn      = std::function<bool(int userId)>;            // re-queue user's pending request

    static RecoveryManager& instance() {
        static RecoveryManager r;
        return r;
    }

    void setCallbacks(AbortFn a, PreemptFn p, RetryFn r) {
        abortFn_ = a; preemptFn_ = p; retryFn_ = r;
    }

    // Given the cycle's participant node names ("U3","R1","U7",...),
    // picks the lowest-priority user in the cycle and aborts them.
    // `priorityLookup` maps userId -> effective priority.
    std::string abortLowestPriority(const std::vector<int>& usersInCycle,
                                     const std::function<int(int)>& priorityLookup) {
        if (usersInCycle.empty() || !abortFn_) return "no victim available";
        int victim = usersInCycle[0];
        int lowest = priorityLookup(victim);
        for (int u : usersInCycle) {
            int p = priorityLookup(u);
            if (p < lowest) { lowest = p; victim = u; }
        }
        bool ok = abortFn_(victim);
        return ok ? ("aborted user " + std::to_string(victim) + " (priority " + std::to_string(lowest) + ")")
                   : ("failed to abort user " + std::to_string(victim));
    }

    std::string preempt(int userId, int resourceId) {
        if (!preemptFn_) return "preemption unavailable";
        bool ok = preemptFn_(userId, resourceId);
        return ok ? ("preempted resource " + std::to_string(resourceId) + " from user " + std::to_string(userId))
                   : "preemption failed";
    }

    std::string retryLater(int userId) {
        if (!retryFn_) return "retry unavailable";
        bool ok = retryFn_(userId);
        return ok ? ("user " + std::to_string(userId) + " requeued for retry") : "retry failed";
    }

private:
    RecoveryManager() = default;
    AbortFn abortFn_;
    PreemptFn preemptFn_;
    RetryFn retryFn_;
};
