#pragma once
#include "Metrics.hpp"
#include "ResourceManager.hpp"
#include "RequestManager.hpp"
#include <sstream>
#include <iomanip>
#include <chrono>

// ============================================================
// AnalyticsManager
// Pulls together Metrics counters + ResourceManager state into the
// human-readable `show-analytics` report: utilization %, most-used
// resources, queue lengths, average waiting/turnaround time,
// throughput, and deadlock detection/recovery counts.
// ============================================================
class AnalyticsManager {
public:
    static std::string buildReport(ResourceManager& rm, RequestManager& reqm) {
        auto& m = Metrics::instance();
        std::ostringstream os;
        os << "===================== ANALYTICS =====================\n";

        long long nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        double elapsedSec = std::max(0.001, (nowMs - m.startEpochMs()) / 1000.0);

        os << "Total requests submitted : " << m.totalRequests.load() << "\n";
        os << "Completed (released)     : " << m.completedRequests.load() << "\n";
        os << "Cancelled                : " << m.cancelledRequests.load() << "\n";
        os << "Timed out (auto-released): " << m.timedOutRequests.load() << "\n";
        os << "Aborted (deadlock/preempt): " << m.abortedRequests.load() << "\n";
        os << "Unsafe-state rejections  : " << m.unsafeRejections.load() << " (Banker's algorithm)\n";
        os << "Deadlocks detected       : " << m.deadlocksDetected.load() << "\n";
        os << "Deadlocks recovered      : " << m.deadlocksRecovered.load() << "\n";
        os << std::fixed << std::setprecision(2);
        os << "Average wait time        : " << m.avgWaitMs() << " ms\n";
        os << "Average turnaround time   : " << m.avgTurnaroundMs() << " ms\n";
        os << "Throughput                : " << (m.completedRequests.load() / elapsedSec) << " completed/sec\n";
        os << "Current wait-queue length : " << reqm.waitQueue().size() << "\n";

        os << "\n-- Resource utilization % (busy time / wall time since session start) --\n";
        auto busy = m.busyMsSnapshot();
        auto usage = m.usageSnapshot();
        std::vector<Resource> resources = rm.all();
        std::sort(resources.begin(), resources.end(), [&](const Resource& a, const Resource& b) {
            long long ua = usage.count(a.id) ? usage[a.id] : 0;
            long long ub = usage.count(b.id) ? usage[b.id] : 0;
            return ua > ub;
        });
        for (auto& r : resources) {
            long long b = busy.count(r.id) ? busy[r.id] : 0;
            double pct = (b / 1000.0) / elapsedSec * 100.0;
            long long u = usage.count(r.id) ? usage[r.id] : 0;
            os << "  [" << r.id << "] " << std::left << std::setw(16) << r.name
               << " type=" << std::setw(14) << resourceTypeToString(r.type)
               << " timesAllocated=" << std::setw(4) << u
               << " utilization=" << std::setw(6) << pct << "%\n";
        }
        os << "=======================================================\n";
        return os.str();
    }
};
