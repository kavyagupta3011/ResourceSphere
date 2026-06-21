#pragma once
#include <semaphore>
#include <map>
#include <mutex>
#include <memory>
#include <stdexcept>

// ============================================================
// SemaphoreManager
// One std::counting_semaphore<256> per resource, sized to that
// resource's totalInstances. This is the textbook "limit concurrent
// access to N identical finite resources" use of counting semaphores
// (GPU=2, Printer=3, Projector=5, ...).
//
// acquire(resourceId, n)  -> blocks (or returns false on tryAcquire)
// release(resourceId, n)  -> returns n permits
//
// Batch acquire/release is implemented by looping single permit
// acquire/release calls, with rollback on partial failure, since the
// standard semaphore API only grants/returns one permit per call.
// ============================================================
class SemaphoreManager {
public:
    static SemaphoreManager& instance() {
        static SemaphoreManager mgr;
        return mgr;
    }

    void registerResource(int resourceId, int totalInstances) {
        std::lock_guard<std::mutex> g(mapMutex_);
        sems_[resourceId] = std::make_unique<std::counting_semaphore<256>>(totalInstances);
    }

    // Non-blocking: try to grab `count` permits atomically (all-or-nothing).
    bool tryAcquire(int resourceId, int count) {
        auto* sem = lookup(resourceId);
        if (!sem) throw std::runtime_error("SemaphoreManager: unknown resource");
        int got = 0;
        for (; got < count; ++got) {
            if (!sem->try_acquire()) break;
        }
        if (got < count) {
            // rollback whatever we grabbed
            for (int i = 0; i < got; ++i) sem->release();
            return false;
        }
        return true;
    }

    void release(int resourceId, int count) {
        auto* sem = lookup(resourceId);
        if (!sem) throw std::runtime_error("SemaphoreManager: unknown resource");
        for (int i = 0; i < count; ++i) sem->release();
    }

    // Resize capacity. Only safe when the resource is fully idle
    // (caller -- ResourceManager -- enforces that by checking
    // availableInstances == totalInstances before calling this).
    void resize(int resourceId, int newTotal) {
        std::lock_guard<std::mutex> g(mapMutex_);
        sems_[resourceId] = std::make_unique<std::counting_semaphore<256>>(newTotal);
    }

    void remove(int resourceId) {
        std::lock_guard<std::mutex> g(mapMutex_);
        sems_.erase(resourceId);
    }

private:
    SemaphoreManager() = default;
    std::counting_semaphore<256>* lookup(int resourceId) {
        std::lock_guard<std::mutex> g(mapMutex_);
        auto it = sems_.find(resourceId);
        if (it == sems_.end()) return nullptr;
        return it->second.get();
    }

    std::mutex mapMutex_;
    std::map<int, std::unique_ptr<std::counting_semaphore<256>>> sems_;
};
