#pragma once
#include "Models.hpp"
#include "UserManager.hpp"
#include "ResourceManager.hpp"
#include "ThreadPool.hpp"
#include "WaitQueueManager.hpp"
#include "Scheduler.hpp"
#include <map>
#include <mutex>
#include <vector>
#include <optional>
#include <atomic>

// ============================================================
// RequestManager
// The orchestration core. Implements the Producer-Consumer pattern:
// request-resource is the PRODUCER (creates a Request, pushes a task
// onto the ThreadPool's queue); the pool's worker threads are the
// CONSUMERS (run tryAllocate against Banker's algorithm + the
// resource's counting_semaphore). Also owns the wait-queue retry
// path, release/cancel/reservation lifecycle, and the hooks the
// deadlock RecoveryManager calls to abort/preempt a user.
// ============================================================
class RequestManager {
public:
    RequestManager(UserManager* um, ResourceManager* rm, size_t poolThreads = 4);

    WaitQueueManager& waitQueue() { return wq_; }
    Scheduler& scheduler() { return scheduler_; }

    // Producer side -------------------------------------------------
    long long submitRequest(int userId, int resourceId, int instances, long long timeoutSeconds = 0);
    long long submitReservation(int userId, int resourceId, int instances,
                                 long long startEpochSec, long long durationSeconds);

    bool releaseRequest(long long requestId);
    bool cancelRequest(long long requestId);
    bool extendReservation(long long requestId, long long extraSeconds);

    // Hooks for RecoveryManager / TimeoutManager ---------------------
    bool abortUser(int userId);                       // abort all of a user's allocated+waiting requests
    bool forcePreempt(int userId, int resourceId);     // force-release one allocation
    bool retryUserNow(int userId);                     // nudge the wait queue
    void scanTimeoutsAndReservations();                // called by TimeoutManager thread
    void cleanupFinished(size_t maxKeep = 2000);       // called by CleanupThread

    std::optional<Request> get(long long requestId) const;
    std::vector<Request> all() const;
    std::vector<Request> allocatedOn(int resourceId) const;

    void setGlobalTimeout(long long seconds) { globalTimeoutSeconds_ = seconds; }
    void setAutoRelease(bool v) { autoReleaseEnabled_ = v; }
    bool autoReleaseEnabled() const { return autoReleaseEnabled_; }

private:
    bool tryAllocate(Request& req); // returns true if committed as ALLOCATED
    void processNew(long long requestId);
    void retryWaitQueueOnce();
    void commitAllocation(Request& req);
    void commitRelease(const Request& req, RequestStatus finalStatus);

    UserManager* um_;
    ResourceManager* rm_;
    ThreadPool pool_;
    WaitQueueManager wq_;
    Scheduler scheduler_;

    mutable std::mutex reqMutex_;
    std::map<long long, Request> requests_;
    std::atomic<long long> nextId_{1};
    std::atomic<long long> globalTimeoutSeconds_{0};
    std::atomic<bool> autoReleaseEnabled_{true};
};
