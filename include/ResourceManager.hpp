#pragma once
#include "Models.hpp"
#include "ReaderWriterLock.hpp"
#include <map>
#include <vector>
#include <optional>

// ============================================================
// ResourceManager
// Thread-safe CRUD over the resource table. Demonstrates the
// Readers-Writers problem: show-resources / show-resource-status /
// show-allocation take shared locks; add-resource / delete-resource /
// modify-resource / change-resource-state take the exclusive lock.
// Each resource also gets a counting_semaphore (SemaphoreManager)
// sized to totalInstances, used as the actual concurrency gate during
// allocation.
// ============================================================
class ResourceManager {
public:
    int addResource(const std::string& name, ResourceType type, int totalInstances, int priority);
    bool deleteResource(int resourceId);
    bool modifyResource(int resourceId, int newTotalInstances, int newPriority);
    bool changeState(int resourceId, ResourceState state);
    bool setMaintenance(int resourceId, bool flag);

    // Used internally by RequestManager/BankersAlgorithm under the ledger lock.
    bool adjustAvailable(int resourceId, int delta); // delta can be negative

    std::optional<Resource> get(int resourceId) const;
    std::vector<Resource> all() const;
    bool exists(int resourceId) const;

private:
    mutable ReaderWriterLock lock_;
    std::map<int, Resource> resources_;
    int nextId_ = 1;
};
