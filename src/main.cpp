#include "UserManager.hpp"
#include "ResourceManager.hpp"
#include "RequestManager.hpp"
#include "ReservationManager.hpp"
#include "BankersAlgorithm.hpp"
#include "DeadlockDetector.hpp"
#include "RecoveryManager.hpp"
#include "AgingManager.hpp"
#include "TimeoutManager.hpp"
#include "CleanupThread.hpp"
#include "Logger.hpp"
#include "Metrics.hpp"
#include "AnalyticsManager.hpp"
#include "Visualizers.hpp"
#include "CommandParser.hpp"

#include <iostream>
#include <iomanip>
#include <map>
#include <functional>
#include <sstream>

using namespace std;

static UserManager userManager;
static ResourceManager resourceManager;
static RequestManager requestManager(&userManager, &resourceManager, 4);
static ReservationManager reservationManager(&requestManager);
static DeadlockDetector deadlockDetector;
static AgingManager agingManager(&requestManager.waitQueue(), &userManager);
static TimeoutManager timeoutManager(&requestManager);
static CleanupThread cleanupThread(&requestManager);

static void printHelp() {
    cout <<
R"(ResourceSphere - Smart Shared Resource Management System
==========================================================
User Management
  add-user <name> <student|employee|phd|faculty|required_on_priority|admin>
  remove-user <userId>
  show-users
  modify-user-priority <userId> <newPriority>

Resource Management
  add-resource <name> <type> <totalInstances> <priority>
     types: gpu cpu_server printer projector meeting_room lab_machine
            camera vr_device microscope conference_hall parking_slot
  delete-resource <resourceId>
  modify-resource <resourceId> <newTotal|-1> <newPriority|-1>
  show-resources
  show-resource-status

Request Management
  request-resource <userId> <resourceId> <instances> [timeoutSeconds]
  release-resource <requestId>
  cancel-request <requestId>
  reserve-resource <userId> <resourceId> <instances> <startEpochSec> <durationSec>
  extend-reservation <requestId> <extraSeconds>

Monitoring
  show-allocation
  show-wait-queue
  show-safe-sequence
  show-resource-utilization
  show-deadlock-graph   (alias: show-rag)

Banker's Algorithm
  show-allocation-matrix
  show-need-matrix
  show-available-vector
  show-safe-sequence

Deadlock
  detect-deadlock
  show-rag
  enable-auto-recovery <on|off>

Starvation / Aging
  show-priorities

Timeout
  set-timeout <seconds>
  enable-auto-release <on|off>

Resource Health
  change-resource-state <resourceId> <available|busy|failed|under_maintenance|offline>
  show-resource-health

Scheduling
  set-scheduler-policy <fcfs|priority|rr|mlq>
  set-quantum <n>

Admin Overrides (deadlock recovery)
  admin-abort-user <userId>
  admin-preempt <userId> <resourceId>

Logging / Analytics
  show-logs [n]
  show-analytics

  help
  exit
)";
}

static void cmdAddUser(vector<string>& a) {
    if (a.size() < 2) { cout << "usage: add-user <name> <type>\n"; return; }
    try {
        UserType t = userTypeFromString(a[1]);
        int id = userManager.addUser(a[0], t);
        cout << "Created user id=" << id << " name=" << a[0] << " type=" << userTypeToString(t)
             << " priority=" << basePriorityForType(t) << "\n";
    } catch (exception& e) { cout << "error: " << e.what() << "\n"; }
}

static void cmdRemoveUser(vector<string>& a) {
    if (a.empty()) { cout << "usage: remove-user <userId>\n"; return; }
    bool ok = userManager.removeUser(stoi(a[0]));
    cout << (ok ? "removed\n" : "no such user\n");
}

static void cmdShowUsers(vector<string>&) {
    cout << left << setw(6) << "ID" << setw(16) << "Name" << setw(24) << "Type"
         << setw(10) << "Base" << "Boosted\n";
    for (auto& u : userManager.all()) {
        cout << setw(6) << u.id << setw(16) << u.name << setw(24) << userTypeToString(u.type)
             << setw(10) << u.basePriority << u.boostedPriority << "\n";
    }
}

static void cmdModifyUserPriority(vector<string>& a) {
    if (a.size() < 2) { cout << "usage: modify-user-priority <userId> <priority>\n"; return; }
    bool ok = userManager.modifyPriority(stoi(a[0]), stoi(a[1]));
    cout << (ok ? "updated\n" : "no such user\n");
}

static void cmdAddResource(vector<string>& a) {
    if (a.size() < 4) { cout << "usage: add-resource <name> <type> <total> <priority>\n"; return; }
    try {
        ResourceType t = resourceTypeFromString(a[1]);
        int total = stoi(a[2]);
        int prio = stoi(a[3]);
        int id = resourceManager.addResource(a[0], t, total, prio);
        BankersAlgorithm::instance().registerResource(id, total);
        cout << "Created resource id=" << id << " name=" << a[0] << " type=" << resourceTypeToString(t)
             << " instances=" << total << "\n";
    } catch (exception& e) { cout << "error: " << e.what() << "\n"; }
}

static void cmdDeleteResource(vector<string>& a) {
    if (a.empty()) { cout << "usage: delete-resource <resourceId>\n"; return; }
    int id = stoi(a[0]);
    bool ok = resourceManager.deleteResource(id);
    if (ok) BankersAlgorithm::instance().removeResource(id);
    cout << (ok ? "deleted\n" : "no such resource\n");
}

static void cmdModifyResource(vector<string>& a) {
    if (a.size() < 3) { cout << "usage: modify-resource <id> <newTotal|-1> <newPriority|-1>\n"; return; }
    int id = stoi(a[0]), total = stoi(a[1]), prio = stoi(a[2]);
    bool ok = resourceManager.modifyResource(id, total, prio);
    if (ok && total >= 0) BankersAlgorithm::instance().resizeResource(id, total);
    cout << (ok ? "modified\n" : "modify failed (unknown id, or resource still has instances checked out)\n");
}

static void cmdShowResources(vector<string>&) {
    cout << left << setw(5) << "ID" << setw(16) << "Name" << setw(19) << "Type"
         << setw(8) << "Total" << setw(10) << "Avail" << setw(8) << "Prio" << "State\n";
    for (auto& r : resourceManager.all()) {
        cout << setw(5) << r.id << setw(16) << r.name << setw(19) << resourceTypeToString(r.type)
             << setw(8) << r.totalInstances << setw(10) << r.availableInstances
             << setw(8) << r.priority << resourceStateToString(r.state) << "\n";
    }
}

static void cmdShowResourceStatus(vector<string>& a) { cmdShowResources(a); }

static void cmdRequestResource(vector<string>& a) {
    if (a.size() < 3) { cout << "usage: request-resource <userId> <resourceId> <instances> [timeoutSec]\n"; return; }
    int userId = stoi(a[0]), resId = stoi(a[1]), inst = stoi(a[2]);
    long long timeout = a.size() > 3 ? stoll(a[3]) : 0;
    long long id = requestManager.submitRequest(userId, resId, inst, timeout);
    if (id < 0) { cout << "rejected: unknown user or resource\n"; return; }
    cout << "submitted request id=" << id << " (processing asynchronously on the thread pool)\n";
}

static void cmdReleaseResource(vector<string>& a) {
    if (a.empty()) { cout << "usage: release-resource <requestId>\n"; return; }
    bool ok = requestManager.releaseRequest(stoll(a[0]));
    cout << (ok ? "released\n" : "no matching ALLOCATED request\n");
}

static void cmdCancelRequest(vector<string>& a) {
    if (a.empty()) { cout << "usage: cancel-request <requestId>\n"; return; }
    bool ok = requestManager.cancelRequest(stoll(a[0]));
    cout << (ok ? "cancelled\n" : "no matching pending/waiting/reserved request\n");
}

static void cmdReserveResource(vector<string>& a) {
    if (a.size() < 5) { cout << "usage: reserve-resource <userId> <resourceId> <instances> <startEpochSec> <durationSec>\n"; return; }
    long long id = reservationManager.reserve(stoi(a[0]), stoi(a[1]), stoi(a[2]), stoll(a[3]), stoll(a[4]));
    if (id < 0) { cout << "rejected: unknown user or resource\n"; return; }
    cout << "reservation id=" << id << "\n";
}

static void cmdExtendReservation(vector<string>& a) {
    if (a.size() < 2) { cout << "usage: extend-reservation <requestId> <extraSeconds>\n"; return; }
    bool ok = reservationManager.extend(stoll(a[0]), stoll(a[1]));
    cout << (ok ? "extended\n" : "no matching reservation/allocation\n");
}

static void cmdShowAllocation(vector<string>&) {
    cout << left << setw(10) << "ReqId" << setw(8) << "User" << setw(10) << "Resource"
         << setw(6) << "Qty" << "Status\n";
    for (auto& r : requestManager.all()) {
        if (r.status != RequestStatus::ALLOCATED) continue;
        cout << setw(10) << r.id << setw(8) << r.userId << setw(10) << r.resourceId
             << setw(6) << r.instancesRequested << requestStatusToString(r.status) << "\n";
    }
}

static void cmdShowWaitQueue(vector<string>&) {
    cout << Visualizers::waitQueue(requestManager.waitQueue(), userManager, resourceManager);
}

static void cmdShowSafeSequence(vector<string>&) {
    cout << Visualizers::safeSequence(userManager);
}

static void cmdShowResourceUtilization(vector<string>&) {
    cout << AnalyticsManager::buildReport(resourceManager, requestManager);
}

static void cmdShowRag(vector<string>&) {
    cout << Visualizers::rag();
}

static void cmdShowAllocationMatrix(vector<string>&) {
    cout << Visualizers::matrix("Allocation Matrix", BankersAlgorithm::instance().allocationMatrix(),
                                 resourceManager, userManager);
}
static void cmdShowNeedMatrix(vector<string>&) {
    cout << Visualizers::matrix("Need Matrix", BankersAlgorithm::instance().needMatrix(),
                                 resourceManager, userManager);
}
static void cmdShowAvailableVector(vector<string>&) {
    cout << Visualizers::availableVector(resourceManager);
}

static void cmdDetectDeadlock(vector<string>&) {
    auto res = deadlockDetector.scanOnce();
    if (!res.deadlockFound) { cout << "no deadlock detected\n"; return; }
    cout << "DEADLOCK DETECTED. Cycle:\n";
    for (size_t i = 0; i < res.cyclePath.size(); ++i) {
        cout << res.cyclePath[i];
        if (i + 1 < res.cyclePath.size()) cout << " -> ";
    }
    cout << "\nusers involved: ";
    for (int u : res.cycleUsers) cout << u << " ";
    cout << "\n(run 'admin-abort-user <id>' or wait for auto-recovery if enabled)\n";
}

static void cmdEnableAutoRecovery(vector<string>& a) {
    if (a.empty()) { cout << "usage: enable-auto-recovery <on|off>\n"; return; }
    bool on = (a[0] == "on" || a[0] == "true" || a[0] == "1");
    deadlockDetector.setAutoRecover(on);
    cout << "auto-recovery " << (on ? "enabled" : "disabled") << "\n";
}

static void cmdShowPriorities(vector<string>& a) { cmdShowUsers(a); }

static void cmdSetTimeout(vector<string>& a) {
    if (a.empty()) { cout << "usage: set-timeout <seconds>\n"; return; }
    requestManager.setGlobalTimeout(stoll(a[0]));
    cout << "default request timeout set to " << a[0] << "s\n";
}

static void cmdEnableAutoRelease(vector<string>& a) {
    if (a.empty()) { cout << "usage: enable-auto-release <on|off>\n"; return; }
    bool on = (a[0] == "on" || a[0] == "true" || a[0] == "1");
    requestManager.setAutoRelease(on);
    cout << "auto-release " << (on ? "enabled" : "disabled") << "\n";
}

static void cmdChangeResourceState(vector<string>& a) {
    if (a.size() < 2) { cout << "usage: change-resource-state <id> <state>\n"; return; }
    try {
        ResourceState s = resourceStateFromString(a[1]);
        bool ok = resourceManager.changeState(stoi(a[0]), s);
        cout << (ok ? "state changed\n" : "no such resource\n");
    } catch (exception& e) { cout << "error: " << e.what() << "\n"; }
}

static void cmdShowResourceHealth(vector<string>&) {
    cout << left << setw(6) << "ID" << setw(16) << "Name" << setw(20) << "State" << "Maintenance\n";
    for (auto& r : resourceManager.all()) {
        cout << setw(6) << r.id << setw(16) << r.name << setw(20) << resourceStateToString(r.state)
             << (r.maintenanceFlag ? "YES" : "no") << "\n";
    }
}

static void cmdSetSchedulerPolicy(vector<string>& a) {
    if (a.empty()) { cout << "usage: set-scheduler-policy <fcfs|priority|rr|mlq>\n"; return; }
    string p = a[0];
    SchedulingPolicy pol;
    if (p == "fcfs") pol = SchedulingPolicy::FCFS;
    else if (p == "priority") pol = SchedulingPolicy::PRIORITY;
    else if (p == "rr") pol = SchedulingPolicy::ROUND_ROBIN;
    else if (p == "mlq") pol = SchedulingPolicy::MULTILEVEL_QUEUE;
    else { cout << "unknown policy\n"; return; }
    requestManager.scheduler().setPolicy(pol);
    cout << "scheduling policy set to " << schedulingPolicyToString(pol) << "\n";
}

static void cmdSetQuantum(vector<string>& a) {
    if (a.empty()) { cout << "usage: set-quantum <n>\n"; return; }
    requestManager.scheduler().setQuantum(stoi(a[0]));
    cout << "quantum set to " << a[0] << "\n";
}

static void cmdAdminAbortUser(vector<string>& a) {
    if (a.empty()) { cout << "usage: admin-abort-user <userId>\n"; return; }
    bool ok = requestManager.abortUser(stoi(a[0]));
    cout << (ok ? "aborted user's active/waiting requests\n" : "nothing to abort\n");
}

static void cmdAdminPreempt(vector<string>& a) {
    if (a.size() < 2) { cout << "usage: admin-preempt <userId> <resourceId>\n"; return; }
    string msg = RecoveryManager::instance().preempt(stoi(a[0]), stoi(a[1]));
    cout << msg << "\n";
}

static void cmdShowLogs(vector<string>& a) {
    size_t n = a.empty() ? 30 : (size_t)stoi(a[0]);
    for (auto& e : Logger::instance().recent(n)) cout << e.format() << "\n";
}

static void cmdShowAnalytics(vector<string>&) {
    cout << AnalyticsManager::buildReport(resourceManager, requestManager);
}

int main() {
    Logger::instance().start("logs/resourcesphere.log");

    // Seed a default admin so the system isn't empty on first run.
    userManager.addUser("system-admin", UserType::ADMIN);

    deadlockDetector.setPriorityLookup([](int userId) {
        auto u = userManager.get(userId);
        return u ? u->effectivePriority() : 0;
    });
    RecoveryManager::instance().setCallbacks(
        [](int userId) { return requestManager.abortUser(userId); },
        [](int userId, int resourceId) { return requestManager.forcePreempt(userId, resourceId); },
        [](int userId) { return requestManager.retryUserNow(userId); }
    );

    deadlockDetector.start(4000);
    agingManager.start(3000, 2, 100);
    timeoutManager.start(1000);
    cleanupThread.start(10000, 2000);

    cout << "ResourceSphere v1.0 - Smart Shared Resource Management System\n";
    cout << "Type 'help' for the command list, 'exit' to quit.\n";

    map<string, function<void(vector<string>&)>> dispatch = {
        {"add-user", cmdAddUser}, {"remove-user", cmdRemoveUser}, {"show-users", cmdShowUsers},
        {"modify-user-priority", cmdModifyUserPriority},
        {"add-resource", cmdAddResource}, {"delete-resource", cmdDeleteResource},
        {"modify-resource", cmdModifyResource}, {"show-resources", cmdShowResources},
        {"show-resource-status", cmdShowResourceStatus},
        {"request-resource", cmdRequestResource}, {"release-resource", cmdReleaseResource},
        {"cancel-request", cmdCancelRequest}, {"reserve-resource", cmdReserveResource},
        {"extend-reservation", cmdExtendReservation},
        {"show-allocation", cmdShowAllocation}, {"show-wait-queue", cmdShowWaitQueue},
        {"show-safe-sequence", cmdShowSafeSequence}, {"show-resource-utilization", cmdShowResourceUtilization},
        {"show-deadlock-graph", cmdShowRag}, {"show-rag", cmdShowRag},
        {"show-allocation-matrix", cmdShowAllocationMatrix}, {"show-need-matrix", cmdShowNeedMatrix},
        {"show-available-vector", cmdShowAvailableVector},
        {"detect-deadlock", cmdDetectDeadlock}, {"enable-auto-recovery", cmdEnableAutoRecovery},
        {"show-priorities", cmdShowPriorities},
        {"set-timeout", cmdSetTimeout}, {"enable-auto-release", cmdEnableAutoRelease},
        {"change-resource-state", cmdChangeResourceState}, {"show-resource-health", cmdShowResourceHealth},
        {"set-scheduler-policy", cmdSetSchedulerPolicy}, {"set-quantum", cmdSetQuantum},
        {"admin-abort-user", cmdAdminAbortUser}, {"admin-preempt", cmdAdminPreempt},
        {"show-logs", cmdShowLogs}, {"show-analytics", cmdShowAnalytics},
    };

    string line;
    while (true) {
        cout << "> " << flush;
        if (!getline(cin, line)) break;
        auto tokens = tokenize(line);
        if (tokens.empty()) continue;
        string cmd = tokens[0];
        vector<string> args(tokens.begin() + 1, tokens.end());
        if (cmd == "exit" || cmd == "quit") break;
        if (cmd == "help") { printHelp(); continue; }
        auto it = dispatch.find(cmd);
        if (it == dispatch.end()) { cout << "unknown command. type 'help'.\n"; continue; }
        try {
            it->second(args);
        } catch (exception& e) {
            cout << "error: " << e.what() << "\n";
        }
    }

    cout << "shutting down background threads...\n";
    timeoutManager.stop();
    cleanupThread.stop();
    agingManager.stop();
    deadlockDetector.stop();
    Logger::instance().stop();
    cout << "bye.\n";
    return 0;
}
