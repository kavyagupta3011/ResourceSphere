#include "ResourceManager.hpp"
#include "SemaphoreManager.hpp"
#include "Logger.hpp"

int ResourceManager::addResource(const std::string& name, ResourceType type, int totalInstances, int priority) {
    WriteGuard wg(lock_);
    int id = nextId_++;
    resources_[id] = Resource(id, name, type, totalInstances, priority);
    SemaphoreManager::instance().registerResource(id, totalInstances);
    Logger::instance().log("admin", "add-resource", "", name + " x" + std::to_string(totalInstances));
    return id;
}

bool ResourceManager::deleteResource(int resourceId) {
    WriteGuard wg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return false;
    Logger::instance().log("admin", "delete-resource", it->second.name, "deleted");
    SemaphoreManager::instance().remove(resourceId);
    resources_.erase(it);
    return true;
}

bool ResourceManager::modifyResource(int resourceId, int newTotalInstances, int newPriority) {
    WriteGuard wg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return false;
    auto& r = it->second;
    std::string old = "total=" + std::to_string(r.totalInstances) + " prio=" + std::to_string(r.priority);
    if (newTotalInstances >= 0 && newTotalInstances != r.totalInstances) {
        if (r.availableInstances != r.totalInstances) {
            return false; // refuse to resize while instances are checked out
        }
        r.totalInstances = newTotalInstances;
        r.availableInstances = newTotalInstances;
        SemaphoreManager::instance().resize(resourceId, newTotalInstances);
    }
    if (newPriority >= 0) r.priority = newPriority;
    Logger::instance().log("admin", "modify-resource", old,
        "total=" + std::to_string(r.totalInstances) + " prio=" + std::to_string(r.priority));
    return true;
}

bool ResourceManager::changeState(int resourceId, ResourceState state) {
    WriteGuard wg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return false;
    std::string old = resourceStateToString(it->second.state);
    it->second.state = state;
    it->second.maintenanceFlag = (state == ResourceState::UNDER_MAINTENANCE);
    Logger::instance().log("admin", "change-resource-state", old, resourceStateToString(state));
    return true;
}

bool ResourceManager::setMaintenance(int resourceId, bool flag) {
    WriteGuard wg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return false;
    it->second.maintenanceFlag = flag;
    if (flag) it->second.state = ResourceState::UNDER_MAINTENANCE;
    return true;
}

bool ResourceManager::adjustAvailable(int resourceId, int delta) {
    WriteGuard wg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return false;
    it->second.availableInstances += delta;
    if (it->second.availableInstances < 0) it->second.availableInstances = 0;
    if (it->second.availableInstances > it->second.totalInstances)
        it->second.availableInstances = it->second.totalInstances;
    return true;
}

std::optional<Resource> ResourceManager::get(int resourceId) const {
    ReadGuard rg(lock_);
    auto it = resources_.find(resourceId);
    if (it == resources_.end()) return std::nullopt;
    return it->second;
}

std::vector<Resource> ResourceManager::all() const {
    ReadGuard rg(lock_);
    std::vector<Resource> out;
    for (auto& [id, r] : resources_) out.push_back(r);
    return out;
}

bool ResourceManager::exists(int resourceId) const {
    ReadGuard rg(lock_);
    return resources_.find(resourceId) != resources_.end();
}
