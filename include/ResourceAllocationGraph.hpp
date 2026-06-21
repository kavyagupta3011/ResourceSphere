#pragma once
#include <map>
#include <set>
#include <vector>
#include <string>
#include <mutex>
#include <sstream>
#include <algorithm>

// ============================================================
// ResourceAllocationGraph (RAG)
// Bipartite directed graph: User-nodes and Resource-nodes.
//   assignment edge   Resource -> User   ("resource is held by user")
//   request edge      User -> Resource   ("user is waiting on resource")
// A cycle in this graph (with single-instance semantics; for
// multi-instance resources a cycle is necessary but not always
// sufficient, which is exactly the textbook caveat we call out in
// show-rag / detect-deadlock output) indicates a deadlock.
// Nodes are keyed as "U<id>" / "R<id>" strings for easy debugging
// and ASCII rendering.
// ============================================================
class ResourceAllocationGraph {
public:
    static ResourceAllocationGraph& instance() {
        static ResourceAllocationGraph g;
        return g;
    }

    static std::string userNode(int id) { return "U" + std::to_string(id); }
    static std::string resourceNode(int id) { return "R" + std::to_string(id); }

    void addAssignment(int resourceId, int userId) {
        std::lock_guard<std::mutex> g(m_);
        adj_[resourceNode(resourceId)].insert(userNode(userId));
        nodes_.insert(resourceNode(resourceId));
        nodes_.insert(userNode(userId));
    }
    void removeAssignment(int resourceId, int userId) {
        std::lock_guard<std::mutex> g(m_);
        adj_[resourceNode(resourceId)].erase(userNode(userId));
    }
    void addRequestEdge(int userId, int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        adj_[userNode(userId)].insert(resourceNode(resourceId));
        nodes_.insert(resourceNode(resourceId));
        nodes_.insert(userNode(userId));
    }
    void removeRequestEdge(int userId, int resourceId) {
        std::lock_guard<std::mutex> g(m_);
        adj_[userNode(userId)].erase(resourceNode(resourceId));
    }

    // DFS-based cycle detection. Returns (found, cyclePathNodeNames).
    std::pair<bool, std::vector<std::string>> detectCycle() {
        std::lock_guard<std::mutex> g(m_);
        std::set<std::string> visited, onStack;
        std::vector<std::string> pathStack;

        for (auto& n : nodes_) {
            if (visited.count(n)) continue;
            std::vector<std::string> cyc;
            if (dfs(n, visited, onStack, pathStack, cyc)) {
                return {true, cyc};
            }
        }
        return {false, {}};
    }

    std::string toAscii() {
        std::lock_guard<std::mutex> g(m_);
        std::ostringstream os;
        if (adj_.empty()) return "(graph is empty - no active allocations or waits)\n";
        for (auto& [from, tos] : adj_) {
            for (auto& to : tos) {
                os << from << " ----> " << to << "\n";
            }
        }
        return os.str();
    }

    std::map<std::string, std::set<std::string>> snapshot() {
        std::lock_guard<std::mutex> g(m_);
        return adj_;
    }

private:
    ResourceAllocationGraph() = default;

    bool dfs(const std::string& node, std::set<std::string>& visited,
             std::set<std::string>& onStack, std::vector<std::string>& pathStack,
             std::vector<std::string>& outCycle) {
        visited.insert(node);
        onStack.insert(node);
        pathStack.push_back(node);

        auto it = adj_.find(node);
        if (it != adj_.end()) {
            for (auto& next : it->second) {
                if (onStack.count(next)) {
                    // build the cycle slice from `next` to end of pathStack
                    auto pos = std::find(pathStack.begin(), pathStack.end(), next);
                    outCycle.assign(pos, pathStack.end());
                    outCycle.push_back(next);
                    return true;
                }
                if (!visited.count(next)) {
                    if (dfs(next, visited, onStack, pathStack, outCycle)) return true;
                }
            }
        }
        pathStack.pop_back();
        onStack.erase(node);
        return false;
    }

    std::mutex m_;
    std::set<std::string> nodes_;
    std::map<std::string, std::set<std::string>> adj_;
};
