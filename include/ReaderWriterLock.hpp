#pragma once
#include <shared_mutex>
#include <map>
#include <mutex>
#include <memory>

// ============================================================
// ReaderWriterLock
// Classic Readers-Writers problem solved with std::shared_mutex.
// Many users concurrently READ resource status / allocation tables
// (show-resource-status, show-allocation) via shared (reader) locks.
// Admin WRITE operations (add-resource, delete-resource,
// modify-resource) take the exclusive (writer) lock, blocking all
// readers and other writers until done. Writer-preference is the
// default behaviour of std::shared_mutex on libstdc++/glibc.
// ============================================================
class ReaderWriterLock {
public:
    void lockRead()    { mutex_.lock_shared(); }
    void unlockRead()  { mutex_.unlock_shared(); }
    void lockWrite()   { mutex_.lock(); }
    void unlockWrite()  { mutex_.unlock(); }

    std::shared_mutex& raw() { return mutex_; }

private:
    std::shared_mutex mutex_;
};

// RAII helpers mirroring std::lock_guard / std::shared_lock naming,
// kept local so call sites read clearly as "this is a reader" /
// "this is a writer".
struct ReadGuard {
    explicit ReadGuard(ReaderWriterLock& l) : lock_(l) { lock_.lockRead(); }
    ~ReadGuard() { lock_.unlockRead(); }
    ReadGuard(const ReadGuard&) = delete;
    ReaderWriterLock& lock_;
};

struct WriteGuard {
    explicit WriteGuard(ReaderWriterLock& l) : lock_(l) { lock_.lockWrite(); }
    ~WriteGuard() { lock_.unlockWrite(); }
    WriteGuard(const WriteGuard&) = delete;
    ReaderWriterLock& lock_;
};
