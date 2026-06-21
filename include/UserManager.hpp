#pragma once
#include "Models.hpp"
#include "ReaderWriterLock.hpp"
#include <map>
#include <vector>
#include <optional>

// ============================================================
// UserManager
// Thread-safe CRUD over the user table. Reads (show-users) take a
// shared (reader) lock; writes (add-user, remove-user,
// modify-user-priority) take the exclusive (writer) lock.
// ============================================================
class UserManager {
public:
    int addUser(const std::string& name, UserType type);
    bool removeUser(int userId);
    bool modifyPriority(int userId, int newPriority); // manual override (admin), separate from aging
    void resetEffectivePriority(int userId, int value);
    int bumpEffectivePriority(int userId, int delta, int cap);

    std::optional<User> get(int userId) const;
    std::vector<User> all() const;
    bool exists(int userId) const;

private:
    mutable ReaderWriterLock lock_;
    std::map<int, User> users_;
    int nextId_ = 1;
};
