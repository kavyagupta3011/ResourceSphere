#include "UserManager.hpp"
#include "Logger.hpp"

int UserManager::addUser(const std::string& name, UserType type) {
    WriteGuard wg(lock_);
    int id = nextId_++;
    users_[id] = User(id, name, type);
    Logger::instance().log(name, "add-user", "", userTypeToString(type));
    return id;
}

bool UserManager::removeUser(int userId) {
    WriteGuard wg(lock_);
    auto it = users_.find(userId);
    if (it == users_.end()) return false;
    Logger::instance().log(it->second.name, "remove-user", "active", "removed");
    users_.erase(it);
    return true;
}

bool UserManager::modifyPriority(int userId, int newPriority) {
    WriteGuard wg(lock_);
    auto it = users_.find(userId);
    if (it == users_.end()) return false;
    int old = it->second.boostedPriority;
    it->second.boostedPriority = newPriority;
    it->second.basePriority = newPriority;
    Logger::instance().log(it->second.name, "modify-user-priority",
                            std::to_string(old), std::to_string(newPriority));
    return true;
}

void UserManager::resetEffectivePriority(int userId, int value) {
    WriteGuard wg(lock_);
    auto it = users_.find(userId);
    if (it != users_.end()) it->second.boostedPriority = value;
}

int UserManager::bumpEffectivePriority(int userId, int delta, int cap) {
    WriteGuard wg(lock_);
    auto it = users_.find(userId);
    if (it == users_.end()) return -1;
    it->second.boostedPriority = std::min(cap, it->second.boostedPriority + delta);
    return it->second.boostedPriority;
}

std::optional<User> UserManager::get(int userId) const {
    ReadGuard rg(lock_);
    auto it = users_.find(userId);
    if (it == users_.end()) return std::nullopt;
    return it->second;
}

std::vector<User> UserManager::all() const {
    ReadGuard rg(lock_);
    std::vector<User> out;
    for (auto& [id, u] : users_) out.push_back(u);
    return out;
}

bool UserManager::exists(int userId) const {
    ReadGuard rg(lock_);
    return users_.find(userId) != users_.end();
}
