#pragma once
#include <string>
#include <chrono>
#include <vector>
#include <map>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <cctype>

// ============================================================
// Core enums shared across every module. Keeping these in one
// header avoids circular includes between core/sync/scheduler/
// bankers/deadlock modules.
// ============================================================

enum class UserType {
    STUDENT = 0,
    EMPLOYEE = 1,
    PHD = 2,
    FACULTY = 3,
    REQUIRED_ON_PRIORITY = 4,
    ADMIN = 5
};

inline std::string userTypeToString(UserType t) {
    switch (t) {
        case UserType::STUDENT: return "STUDENT";
        case UserType::EMPLOYEE: return "EMPLOYEE";
        case UserType::PHD: return "PHD";
        case UserType::FACULTY: return "FACULTY";
        case UserType::REQUIRED_ON_PRIORITY: return "REQUIRED_ON_PRIORITY";
        case UserType::ADMIN: return "ADMIN";
    }
    return "UNKNOWN";
}

inline UserType userTypeFromString(const std::string& sIn) {
    std::string s = sIn;
    for (auto& c : s) c = (char)toupper(c);
    if (s == "STUDENT") return UserType::STUDENT;
    if (s == "EMPLOYEE") return UserType::EMPLOYEE;
    if (s == "PHD") return UserType::PHD;
    if (s == "FACULTY") return UserType::FACULTY;
    if (s == "REQUIRED_ON_PRIORITY") return UserType::REQUIRED_ON_PRIORITY;
    if (s == "ADMIN") return UserType::ADMIN;
    throw std::invalid_argument("Unknown user type: " + sIn);
}

// Base priority derived purely from user type. Admin has managerial
// override power but isn't a "requester" priority level, so we give
// it a high numeric value too (it can still issue requests).
inline int basePriorityForType(UserType t) {
    switch (t) {
        case UserType::STUDENT: return 10;
        case UserType::EMPLOYEE: return 20;
        case UserType::PHD: return 30;
        case UserType::FACULTY: return 40;
        case UserType::REQUIRED_ON_PRIORITY: return 50;
        case UserType::ADMIN: return 60;
    }
    return 0;
}

enum class ResourceType {
    GPU, CPU_SERVER, PRINTER, PROJECTOR, MEETING_ROOM, LAB_MACHINE,
    CAMERA, VR_DEVICE, MICROSCOPE, CONFERENCE_HALL, PARKING_SLOT
};

inline std::string resourceTypeToString(ResourceType t) {
    switch (t) {
        case ResourceType::GPU: return "GPU";
        case ResourceType::CPU_SERVER: return "CPU_SERVER";
        case ResourceType::PRINTER: return "PRINTER";
        case ResourceType::PROJECTOR: return "PROJECTOR";
        case ResourceType::MEETING_ROOM: return "MEETING_ROOM";
        case ResourceType::LAB_MACHINE: return "LAB_MACHINE";
        case ResourceType::CAMERA: return "CAMERA";
        case ResourceType::VR_DEVICE: return "VR_DEVICE";
        case ResourceType::MICROSCOPE: return "MICROSCOPE";
        case ResourceType::CONFERENCE_HALL: return "CONFERENCE_HALL";
        case ResourceType::PARKING_SLOT: return "PARKING_SLOT";
    }
    return "UNKNOWN";
}

inline ResourceType resourceTypeFromString(const std::string& sIn) {
    std::string s = sIn;
    for (auto& c : s) c = (char)toupper(c);
    if (s == "GPU") return ResourceType::GPU;
    if (s == "CPU_SERVER") return ResourceType::CPU_SERVER;
    if (s == "PRINTER") return ResourceType::PRINTER;
    if (s == "PROJECTOR") return ResourceType::PROJECTOR;
    if (s == "MEETING_ROOM") return ResourceType::MEETING_ROOM;
    if (s == "LAB_MACHINE") return ResourceType::LAB_MACHINE;
    if (s == "CAMERA") return ResourceType::CAMERA;
    if (s == "VR_DEVICE") return ResourceType::VR_DEVICE;
    if (s == "MICROSCOPE") return ResourceType::MICROSCOPE;
    if (s == "CONFERENCE_HALL") return ResourceType::CONFERENCE_HALL;
    if (s == "PARKING_SLOT") return ResourceType::PARKING_SLOT;
    throw std::invalid_argument("Unknown resource type: " + sIn);
}

enum class ResourceState {
    AVAILABLE, BUSY, FAILED, UNDER_MAINTENANCE, OFFLINE
};

inline std::string resourceStateToString(ResourceState s) {
    switch (s) {
        case ResourceState::AVAILABLE: return "AVAILABLE";
        case ResourceState::BUSY: return "BUSY";
        case ResourceState::FAILED: return "FAILED";
        case ResourceState::UNDER_MAINTENANCE: return "UNDER_MAINTENANCE";
        case ResourceState::OFFLINE: return "OFFLINE";
    }
    return "UNKNOWN";
}

inline ResourceState resourceStateFromString(const std::string& sIn) {
    std::string s = sIn;
    for (auto& c : s) c = (char)toupper(c);
    if (s == "AVAILABLE") return ResourceState::AVAILABLE;
    if (s == "BUSY") return ResourceState::BUSY;
    if (s == "FAILED") return ResourceState::FAILED;
    if (s == "UNDER_MAINTENANCE") return ResourceState::UNDER_MAINTENANCE;
    if (s == "OFFLINE") return ResourceState::OFFLINE;
    throw std::invalid_argument("Unknown resource state: " + sIn);
}

enum class RequestStatus {
    PENDING,        // sitting in producer-consumer queue, not yet evaluated
    WAITING,        // evaluated, unsafe/unavailable -> parked in wait queue
    ALLOCATED,      // granted
    RELEASED,       // user released voluntarily
    CANCELLED,      // user/admin cancelled while waiting
    TIMED_OUT,      // auto-released by TimeoutManager
    ABORTED,        // killed by deadlock RecoveryManager
    RESERVED        // future reservation, not yet active
};

inline std::string requestStatusToString(RequestStatus s) {
    switch (s) {
        case RequestStatus::PENDING: return "PENDING";
        case RequestStatus::WAITING: return "WAITING";
        case RequestStatus::ALLOCATED: return "ALLOCATED";
        case RequestStatus::RELEASED: return "RELEASED";
        case RequestStatus::CANCELLED: return "CANCELLED";
        case RequestStatus::TIMED_OUT: return "TIMED_OUT";
        case RequestStatus::ABORTED: return "ABORTED";
        case RequestStatus::RESERVED: return "RESERVED";
    }
    return "UNKNOWN";
}

enum class SchedulingPolicy {
    FCFS, PRIORITY, ROUND_ROBIN, MULTILEVEL_QUEUE
};

inline std::string schedulingPolicyToString(SchedulingPolicy p) {
    switch (p) {
        case SchedulingPolicy::FCFS: return "FCFS";
        case SchedulingPolicy::PRIORITY: return "PRIORITY";
        case SchedulingPolicy::ROUND_ROBIN: return "ROUND_ROBIN";
        case SchedulingPolicy::MULTILEVEL_QUEUE: return "MULTILEVEL_QUEUE";
    }
    return "UNKNOWN";
}

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

inline long long nowMillis() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        Clock::now().time_since_epoch()).count();
}

inline std::string wallClockTimestamp() {
    auto t = std::chrono::system_clock::now();
    std::time_t tt = std::chrono::system_clock::to_time_t(t);
    char buf[32];
    std::tm tmv{};
    localtime_r(&tt, &tmv);
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", &tmv);
    return std::string(buf);
}
