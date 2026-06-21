#pragma once
#include "BankersAlgorithm.hpp"
#include "ResourceAllocationGraph.hpp"
#include "WaitQueueManager.hpp"
#include "ResourceManager.hpp"
#include "UserManager.hpp"
#include <sstream>
#include <iomanip>

// ============================================================
// Visualizers
// ASCII renderers for the structures that make this project read
// like a miniature OS: the Resource Allocation Graph, Banker's
// algorithm matrices, safe sequence, and the live wait queue.
// ============================================================
class Visualizers {
public:
    static std::string rag() {
        std::ostringstream os;
        os << "---- Resource Allocation Graph ----\n";
        os << ResourceAllocationGraph::instance().toAscii();
        auto [cyc, path] = ResourceAllocationGraph::instance().detectCycle();
        if (cyc) {
            os << "\n*** CYCLE DETECTED ***\n";
            for (size_t i = 0; i < path.size(); ++i) {
                os << path[i];
                if (i + 1 < path.size()) os << " ----> ";
            }
            os << "\n";
        } else {
            os << "(no cycle - graph is acyclic)\n";
        }
        return os.str();
    }

    static std::string safeSequence(UserManager& um) {
        std::ostringstream os;
        auto [safe, seq] = BankersAlgorithm::instance().isSafe();
        os << "Safe state: " << (safe ? "YES" : "NO") << "\n";
        if (safe) {
            os << "Safe sequence:\n";
            for (size_t i = 0; i < seq.size(); ++i) {
                auto u = um.get(seq[i]);
                os << "  " << (u ? u->name : ("user" + std::to_string(seq[i])));
                if (i + 1 < seq.size()) os << "\n   |\n   v\n";
            }
            os << "\n";
        } else {
            os << "No safe sequence exists with current Allocation/Max/Available state.\n";
        }
        return os.str();
    }

    static std::string availableVector(ResourceManager& rm) {
        std::ostringstream os;
        os << std::left;
        os << "Resource              Available\n";
        for (auto& r : rm.all()) {
            os << std::setw(22) << (r.name + "[" + std::to_string(r.id) + "]")
               << BankersAlgorithm::instance().available(r.id) << "\n";
        }
        return os.str();
    }

    static std::string matrix(const std::string& title, std::map<int, std::map<int,int>> mat,
                               ResourceManager& rm, UserManager& um) {
        std::ostringstream os;
        auto resources = rm.all();
        const int colW = 14;
        os << title << "\n" << std::left << std::setw(14) << " ";
        for (auto& r : resources) {
            std::string label = r.name.substr(0, colW - 2);
            os << std::left << std::setw(colW) << label;
        }
        os << "\n";
        for (auto& [userId, row] : mat) {
            auto u = um.get(userId);
            std::string uname = u ? u->name : ("user" + std::to_string(userId));
            os << std::left << std::setw(14) << uname.substr(0, 13);
            for (auto& r : resources) {
                auto it = row.find(r.id);
                os << std::left << std::setw(colW) << (it != row.end() ? it->second : 0);
            }
            os << "\n";
        }
        return os.str();
    }

    static std::string waitQueue(WaitQueueManager& wq, UserManager& um, ResourceManager& rm) {
        std::ostringstream os;
        auto order = wq.orderedQueue();
        os << "Position  Request  User                Resource             Priority\n";
        int pos = 1;
        for (auto id : order) {
            auto e = wq.get(id);
            if (!e) continue;
            auto u = um.get(e->request.userId);
            auto r = rm.get(e->request.resourceId);
            os << std::left << std::setw(10) << pos++
               << std::setw(9) << id
               << std::setw(20) << (u ? u->name : "?")
               << std::setw(21) << (r ? r->name : "?")
               << e->priority << "\n";
        }
        if (order.empty()) os << "(wait queue is empty)\n";
        return os.str();
    }
};
