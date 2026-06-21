#include "RequestManager.hpp"
#include "BankersAlgorithm.hpp"
#include "SemaphoreManager.hpp"
#include "ResourceAllocationGraph.hpp"
#include "MutexManager.hpp"
#include "Metrics.hpp"
#include "Logger.hpp"
#include <chrono>

RequestManager::RequestManager(UserManager* um, ResourceManager* rm, size_t poolThreads)
    : um_(um), rm_(rm), pool_(poolThreads) {
    wq_.setScheduler(&scheduler_);
}

long long RequestManager::submitRequest(int userId, int resourceId, int instances, long long timeoutSeconds) {
    if (!um_->exists(userId) || !rm_->exists(resourceId)) return -1;
    auto resOpt = rm_->get(resourceId);
    if (!resOpt) return -1;

    long long id = nextId_++;
    Request req;
    req.id = id;
    req.userId = userId;
    req.resourceId = resourceId;
    req.instancesRequested = instances;
    req.status = RequestStatus::PENDING;
    req.submitTime = Clock::now();
    req.timeoutSeconds = timeoutSeconds > 0 ? timeoutSeconds : globalTimeoutSeconds_.load();

    BankersAlgorithm::instance().ensureMaxClaim(userId, resourceId);
    ResourceAllocationGraph::instance().addRequestEdge(userId, resourceId);

    {
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[id] = req;
    }
    Metrics::instance().totalRequests++;
    Logger::instance().log(std::to_string(userId), "request-resource",
                            "", "resource=" + std::to_string(resourceId) + " x" + std::to_string(instances));

    pool_.submit([this, id] { processNew(id); });
    return id;
}

long long RequestManager::submitReservation(int userId, int resourceId, int instances,
                                             long long startEpochSec, long long durationSeconds) {
    if (!um_->exists(userId) || !rm_->exists(resourceId)) return -1;
    long long id = nextId_++;
    Request req;
    req.id = id;
    req.userId = userId;
    req.resourceId = resourceId;
    req.instancesRequested = instances;
    req.isReservation = true;
    req.reservationStartEpochSec = startEpochSec;
    req.durationSeconds = durationSeconds;
    req.submitTime = Clock::now();

    auto nowEpoch = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    BankersAlgorithm::instance().ensureMaxClaim(userId, resourceId);

    if (startEpochSec <= nowEpoch) {
        // immediate reservation -> treat like a normal request right away
        req.status = RequestStatus::PENDING;
        ResourceAllocationGraph::instance().addRequestEdge(userId, resourceId);
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            requests_[id] = req;
        }
        Metrics::instance().totalRequests++;
        pool_.submit([this, id] { processNew(id); });
    } else {
        req.status = RequestStatus::RESERVED;
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[id] = req;
    }
    Logger::instance().log(std::to_string(userId), "reserve-resource",
                            "", "resource=" + std::to_string(resourceId) + " start=" + std::to_string(startEpochSec));
    return id;
}

void RequestManager::processNew(long long requestId) {
    Request snapshot;
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        auto it = requests_.find(requestId);
        if (it == requests_.end()) return;
        snapshot = it->second;
    }
    if (snapshot.status != RequestStatus::PENDING) return;

    if (tryAllocate(snapshot)) {
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[requestId] = snapshot;
    } else {
        snapshot.status = RequestStatus::WAITING;
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            requests_[requestId] = snapshot;
        }
        auto userOpt = um_->get(snapshot.userId);
        int prio = userOpt ? userOpt->effectivePriority() : 0;
        UserType type = userOpt ? userOpt->type : UserType::STUDENT;
        wq_.add(snapshot, prio, type);
    }
}

bool RequestManager::tryAllocate(Request& req) {
    auto resOpt = rm_->get(req.resourceId);
    if (!resOpt) return false;
    if (resOpt->state != ResourceState::AVAILABLE || resOpt->maintenanceFlag) return false;

    std::lock_guard<std::mutex> ledger(MutexManager::instance().ledgerMutex());

    bool bankersOk = BankersAlgorithm::instance().requestAllocation(req.userId, req.resourceId, req.instancesRequested);
    if (!bankersOk) {
        Metrics::instance().unsafeRejections++;
        return false;
    }
    bool semOk = SemaphoreManager::instance().tryAcquire(req.resourceId, req.instancesRequested);
    if (!semOk) {
        // Should not normally happen if ledgers are kept in sync; rollback banker's commit.
        BankersAlgorithm::instance().release(req.userId, req.resourceId, req.instancesRequested);
        return false;
    }
    commitAllocation(req);
    return true;
}

void RequestManager::commitAllocation(Request& req) {
    rm_->adjustAvailable(req.resourceId, -req.instancesRequested);
    ResourceAllocationGraph::instance().removeRequestEdge(req.userId, req.resourceId);
    ResourceAllocationGraph::instance().addAssignment(req.resourceId, req.userId);
    req.status = RequestStatus::ALLOCATED;
    req.startTime = Clock::now();
    Metrics::instance().bumpUsage(req.resourceId);
    auto waitMs = std::chrono::duration_cast<std::chrono::milliseconds>(req.startTime - req.submitTime).count();
    Metrics::instance().addWaitTime(waitMs);
    Logger::instance().log(std::to_string(req.userId), "allocate",
                            "", "resource=" + std::to_string(req.resourceId) + " x" + std::to_string(req.instancesRequested));
}

void RequestManager::commitRelease(const Request& req, RequestStatus finalStatus) {
    BankersAlgorithm::instance().release(req.userId, req.resourceId, req.instancesRequested);
    SemaphoreManager::instance().release(req.resourceId, req.instancesRequested);
    rm_->adjustAvailable(req.resourceId, req.instancesRequested);
    ResourceAllocationGraph::instance().removeAssignment(req.resourceId, req.userId);

    auto end = Clock::now();
    auto turnaround = std::chrono::duration_cast<std::chrono::milliseconds>(end - req.submitTime).count();
    Metrics::instance().addTurnaroundTime(turnaround);
    auto busy = std::chrono::duration_cast<std::chrono::milliseconds>(end - req.startTime).count();
    Metrics::instance().bumpBusyMs(req.resourceId, busy);

    if (finalStatus == RequestStatus::RELEASED) Metrics::instance().completedRequests++;
    else if (finalStatus == RequestStatus::TIMED_OUT) Metrics::instance().timedOutRequests++;
    else if (finalStatus == RequestStatus::ABORTED) Metrics::instance().abortedRequests++;

    Logger::instance().log(std::to_string(req.userId), "release",
                            "resource=" + std::to_string(req.resourceId), requestStatusToString(finalStatus));
}

bool RequestManager::releaseRequest(long long requestId) {
    Request req;
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        auto it = requests_.find(requestId);
        if (it == requests_.end() || it->second.status != RequestStatus::ALLOCATED) return false;
        req = it->second;
    }
    {
        std::lock_guard<std::mutex> ledger(MutexManager::instance().ledgerMutex());
        commitRelease(req, RequestStatus::RELEASED);
    }
    req.status = RequestStatus::RELEASED;
    req.endTime = Clock::now();
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[requestId] = req;
    }
    pool_.submit([this] { retryWaitQueueOnce(); });
    return true;
}

bool RequestManager::cancelRequest(long long requestId) {
    std::lock_guard<std::mutex> g(reqMutex_);
    auto it = requests_.find(requestId);
    if (it == requests_.end()) return false;
    auto& req = it->second;
    if (req.status != RequestStatus::WAITING && req.status != RequestStatus::PENDING &&
        req.status != RequestStatus::RESERVED) return false;
    req.status = RequestStatus::CANCELLED;
    req.endTime = Clock::now();
    wq_.remove(requestId);
    ResourceAllocationGraph::instance().removeRequestEdge(req.userId, req.resourceId);
    Metrics::instance().cancelledRequests++;
    Logger::instance().log(std::to_string(req.userId), "cancel-request", "", std::to_string(requestId));
    return true;
}

bool RequestManager::extendReservation(long long requestId, long long extraSeconds) {
    std::lock_guard<std::mutex> g(reqMutex_);
    auto it = requests_.find(requestId);
    if (it == requests_.end()) return false;
    auto& req = it->second;
    if (req.status != RequestStatus::RESERVED && req.status != RequestStatus::ALLOCATED) return false;
    req.durationSeconds += extraSeconds;
    Logger::instance().log(std::to_string(req.userId), "extend-reservation",
                            std::to_string(req.durationSeconds - extraSeconds), std::to_string(req.durationSeconds));
    return true;
}

void RequestManager::retryWaitQueueOnce() {
    auto order = wq_.orderedQueue();
    for (auto id : order) {
        Request snapshot;
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            auto it = requests_.find(id);
            if (it == requests_.end() || it->second.status != RequestStatus::WAITING) continue;
            snapshot = it->second;
        }
        if (tryAllocate(snapshot)) {
            std::lock_guard<std::mutex> g(reqMutex_);
            requests_[id] = snapshot;
            wq_.remove(id);
        }
    }
}

bool RequestManager::abortUser(int userId) {
    std::vector<long long> toForceRelease;
    std::vector<long long> toCancelWaiting;
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        for (auto& [id, r] : requests_) {
            if (r.userId != userId) continue;
            if (r.status == RequestStatus::ALLOCATED) toForceRelease.push_back(id);
            else if (r.status == RequestStatus::WAITING) toCancelWaiting.push_back(id);
        }
    }
    bool any = false;
    for (auto id : toForceRelease) {
        Request req;
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            req = requests_[id];
        }
        {
            std::lock_guard<std::mutex> ledger(MutexManager::instance().ledgerMutex());
            commitRelease(req, RequestStatus::ABORTED);
        }
        req.status = RequestStatus::ABORTED;
        req.endTime = Clock::now();
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[id] = req;
        any = true;
    }
    for (auto id : toCancelWaiting) {
        std::lock_guard<std::mutex> g(reqMutex_);
        auto it = requests_.find(id);
        if (it == requests_.end()) continue;
        it->second.status = RequestStatus::ABORTED;
        it->second.endTime = Clock::now();
        wq_.remove(id);
        ResourceAllocationGraph::instance().removeRequestEdge(it->second.userId, it->second.resourceId);
        Metrics::instance().abortedRequests++;
        any = true;
    }
    if (any) pool_.submit([this] { retryWaitQueueOnce(); });
    return any;
}

bool RequestManager::forcePreempt(int userId, int resourceId) {
    long long target = -1;
    Request req;
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        for (auto& [id, r] : requests_) {
            if (r.userId == userId && r.resourceId == resourceId && r.status == RequestStatus::ALLOCATED) {
                target = id; req = r; break;
            }
        }
    }
    if (target < 0) return false;
    {
        std::lock_guard<std::mutex> ledger(MutexManager::instance().ledgerMutex());
        commitRelease(req, RequestStatus::ABORTED);
    }
    req.status = RequestStatus::ABORTED;
    req.endTime = Clock::now();
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        requests_[target] = req;
    }
    pool_.submit([this] { retryWaitQueueOnce(); });
    return true;
}

bool RequestManager::retryUserNow(int) {
    pool_.submit([this] { retryWaitQueueOnce(); });
    return true;
}

void RequestManager::scanTimeoutsAndReservations() {
    auto nowSteady = Clock::now();
    auto nowEpoch = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    std::vector<long long> toTimeout;
    std::vector<long long> toActivate;
    {
        std::lock_guard<std::mutex> g(reqMutex_);
        for (auto& [id, r] : requests_) {
            if (autoReleaseEnabled_ && r.status == RequestStatus::ALLOCATED && r.timeoutSeconds > 0) {
                auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(nowSteady - r.startTime).count();
                if (elapsed >= r.timeoutSeconds) toTimeout.push_back(id);
            }
            if (r.status == RequestStatus::RESERVED && r.reservationStartEpochSec <= nowEpoch) {
                toActivate.push_back(id);
            }
        }
    }
    for (auto id : toTimeout) {
        Request req;
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            req = requests_[id];
        }
        {
            std::lock_guard<std::mutex> ledger(MutexManager::instance().ledgerMutex());
            commitRelease(req, RequestStatus::TIMED_OUT);
        }
        req.status = RequestStatus::TIMED_OUT;
        req.endTime = Clock::now();
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            requests_[id] = req;
        }
        pool_.submit([this] { retryWaitQueueOnce(); });
    }
    for (auto id : toActivate) {
        int uid = -1, ridRes = -1;
        {
            std::lock_guard<std::mutex> g(reqMutex_);
            auto it = requests_.find(id);
            if (it == requests_.end()) continue;
            it->second.status = RequestStatus::PENDING;
            uid = it->second.userId;
            ridRes = it->second.resourceId;
        }
        ResourceAllocationGraph::instance().addRequestEdge(uid, ridRes);
        pool_.submit([this, id] { processNew(id); });
    }
}

std::optional<Request> RequestManager::get(long long requestId) const {
    std::lock_guard<std::mutex> g(reqMutex_);
    auto it = requests_.find(requestId);
    if (it == requests_.end()) return std::nullopt;
    return it->second;
}

std::vector<Request> RequestManager::all() const {
    std::lock_guard<std::mutex> g(reqMutex_);
    std::vector<Request> out;
    for (auto& [id, r] : requests_) out.push_back(r);
    return out;
}

std::vector<Request> RequestManager::allocatedOn(int resourceId) const {
    std::lock_guard<std::mutex> g(reqMutex_);
    std::vector<Request> out;
    for (auto& [id, r] : requests_) {
        if (r.resourceId == resourceId && r.status == RequestStatus::ALLOCATED) out.push_back(r);
    }
    return out;
}

void RequestManager::cleanupFinished(size_t maxKeep) {
    std::lock_guard<std::mutex> g(reqMutex_);
    if (requests_.size() <= maxKeep) return;
    size_t toRemove = requests_.size() - maxKeep;
    for (auto it = requests_.begin(); it != requests_.end() && toRemove > 0; ) {
        bool finished = it->second.status == RequestStatus::RELEASED ||
                         it->second.status == RequestStatus::CANCELLED ||
                         it->second.status == RequestStatus::TIMED_OUT ||
                         it->second.status == RequestStatus::ABORTED;
        if (finished) { it = requests_.erase(it); toRemove--; }
        else ++it;
    }
}
