#pragma once
#include "RequestManager.hpp"

// ============================================================
// ReservationManager
// Thin facade over RequestManager's reservation lifecycle so the
// CLI/reservation concerns are named distinctly from core request
// handling, matching the spec's module layout. All real state lives
// in RequestManager (a Reservation IS a Request with isReservation
// set), avoiding a second parallel bookkeeping structure that could
// drift out of sync.
// ============================================================
class ReservationManager {
public:
    explicit ReservationManager(RequestManager* rm) : rm_(rm) {}

    long long reserve(int userId, int resourceId, int instances, long long startEpochSec, long long durationSeconds) {
        return rm_->submitReservation(userId, resourceId, instances, startEpochSec, durationSeconds);
    }
    bool extend(long long requestId, long long extraSeconds) {
        return rm_->extendReservation(requestId, extraSeconds);
    }
    bool cancel(long long requestId) {
        return rm_->cancelRequest(requestId);
    }

private:
    RequestManager* rm_;
};
