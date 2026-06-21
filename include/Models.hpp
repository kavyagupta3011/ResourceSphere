#pragma once
#include "Types.hpp"
#include <atomic>

struct User {
    int id;
    std::string name;
    UserType type;
    int basePriority;     // fixed, derived from type
    int boostedPriority;  // mutated by AgingManager while waiting
    bool active = true;

    User() = default;
    User(int id_, std::string name_, UserType type_)
        : id(id_), name(std::move(name_)), type(type_),
          basePriority(basePriorityForType(type_)),
          boostedPriority(basePriorityForType(type_)) {}

    int effectivePriority() const { return boostedPriority; }
};

struct Resource {
    int id;
    std::string name;
    ResourceType type;
    int totalInstances;
    int availableInstances;
    int priority;           // admin-assigned importance of this resource
    ResourceState state = ResourceState::AVAILABLE;
    bool maintenanceFlag = false;

    Resource() = default;
    Resource(int id_, std::string name_, ResourceType type_, int total, int priority_)
        : id(id_), name(std::move(name_)), type(type_),
          totalInstances(total), availableInstances(total), priority(priority_) {}
};

// A single request flowing through the producer-consumer pipeline.
struct Request {
    long long id;
    int userId;
    int resourceId;
    int instancesRequested;
    RequestStatus status = RequestStatus::PENDING;

    TimePoint submitTime;
    TimePoint startTime;   // when allocation actually happened
    TimePoint endTime;     // when released/timed-out/cancelled

    bool isReservation = false;
    long long reservationStartEpochSec = 0; // when a future reservation should activate
    long long durationSeconds = 0;          // 0 = until manually released
    long long timeoutSeconds = 0;           // auto-release after this many seconds (0 = none)

    int effectivePriorityAtSubmit = 0; // snapshot, mutated copy lives in WaitQueueManager

    Request() = default;
};
