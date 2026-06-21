# ResourceSphere

A multithreaded, pure C++20 command-line **Smart Shared Resource
Management System**. It manages a pool of finite, shared resources (GPUs,
printers, lab machines, meeting rooms, etc.) across multiple users,
deciding in real time who gets what, who has to wait, and how to recover
when things go wrong - using actual OS-level concurrency primitives
(mutexes, semaphores, condition variables, background threads).

---

## Features

- **User & resource management** — add/remove users (with types: student,
  employee, phd, faculty, required_on_priority, admin), add/remove/modify
  resources with a configurable number of instances.
- **Request lifecycle** — submit a request, get allocated, release, cancel,
  or reserve a resource for a future time window.
- **Banker's Algorithm** — Available/Allocation/Max/Need matrices and a
  safety check run before every grant, so a request is refused if it would
  put the system in an unsafe state, even if raw capacity exists.
- **Deadlock detection & recovery** — a Resource Allocation Graph with
  cycle detection (checked on a background thread and on demand), plus
  auto-recovery that aborts the lowest-priority user in a cycle, or manual
  admin override (abort/preempt).
- **Scheduling policies** — FCFS, Priority, Round Robin, and Multilevel
  Queue, switchable at runtime, governing the order queued requests are
  retried.
- **Aging / starvation prevention** — waiting users' effective priority
  climbs over time so long-waiters can't be perpetually skipped by newer,
  higher-priority requests.
- **Timeouts & auto-release** — allocations can be auto-released after a
  configurable hold time.
- **Reservations** — reserve a resource for a future start time, with
  extension support.
- **Resource health** — mark resources AVAILABLE / BUSY / FAILED /
  UNDER_MAINTENANCE / OFFLINE; failed/offline resources refuse new
  allocations.
- **Logging & analytics** — an async logger writes a full audit trail;
  `show-analytics` reports utilization %, average wait/turnaround time,
  throughput, and deadlock/rejection counts.
- All of the above is genuinely concurrent: a thread pool processes
  requests, semaphores gate access per resource, and five background
  threads (deadlock detector, aging manager, timeout manager, cleanup
  thread, logger) run continuously alongside the CLI.

---

## Requirements

| Platform | What you need |
|---|---|
| Linux | `g++ >= 10` (or `clang++ >= 12`) and `make` |
| macOS | Xcode command line tools (`xcode-select --install`), which includes a C++20-capable `clang++`, plus `make` |
| Windows | WSL2 with Ubuntu (see below), then the same Linux instructions apply inside it |

The code uses `std::counting_semaphore`, `std::shared_mutex`,
`std::condition_variable`, and structured bindings — genuine C++20
features, so older compilers won't build it.

### Windows: setting up WSL

1. In PowerShell **as Administrator**: `wsl --install`, then restart when
   prompted.
2. On first launch, Ubuntu asks you to create a Unix username/password
   (separate from Windows login).
3. Install build tools inside Ubuntu:
   ```bash
   sudo apt update
   sudo apt install -y g++ make
   ```
4. Navigate to the project (if it's on `D:`, it's reachable at `/mnt/d/...`):
   ```bash
   cd /mnt/d/ResourceSphere
   ```

---

## Running instructions

```bash
# Build
make
./rsphere

# or, with CMake
mkdir build && cd build
cmake .. && cmake --build .
./rsphere
```

The binary is named `rsphere`, not `resourcesphere` — this avoids it
colliding with the `ResourceSphere/` folder name on case-insensitive
filesystems (default on Windows/macOS).

**If you change source files (or pull an update) and `make` says
`Nothing to be done for 'all'`** even though something changed, force a
clean rebuild:
```bash
rm -f rsphere
make
./rsphere
```

Once running, type `help` inside the CLI for the full list of commands. Type `exit` to quit (shuts down all background threads and returns almost instantly).

User id 1 is always `system-admin`, created automatically - your first
`add-user` gets id 2. Resource ids are a separate counter that also starts
at 1.

### Example

```
> add-user alice student
> add-user bob faculty
> add-resource gpuA gpu 1 10
> add-resource gpuB gpu 1 10
> request-resource 2 1 1      # alice takes gpuA
> request-resource 3 2 1      # bob takes gpuB
> request-resource 2 2 1      # alice now waits on gpuB
> request-resource 3 1 1      # bob now waits on gpuA -> circular wait
> detect-deadlock             # cycle found: R1->U2->R2->U3->R1
> admin-abort-user 3          # recovery: abort bob, alice's wait resolves
> show-allocation
> exit
```

---

## Project structure — what each module does

```
ResourceSphere/
  include/
    Types.hpp                 Core enums shared everywhere: UserType,
                               ResourceType, ResourceState, RequestStatus,
                               SchedulingPolicy, and time helpers.
    MutexManager.hpp           Named mutex registry + the ledger lock that
                               guards every allocation transaction.
    ReaderWriterLock.hpp        std::shared_mutex wrapper for the
                               readers-writers pattern: show-* commands
                               take shared (read) locks, admin writes take
                               exclusive locks.
    SemaphoreManager.hpp        One std::counting_semaphore per resource,
                               sized to its instance count — the raw
                               concurrency gate.
    ThreadPool.hpp              Worker-thread pool that consumes submitted
                               requests (the producer-consumer pipeline).
    BankersAlgorithm.hpp        Available/Allocation/Max/Need matrices +
                               the safety algorithm run before every grant.
    ResourceAllocationGraph.hpp  Bipartite user/resource graph used for
                               deadlock detection.
    DeadlockDetector.hpp        Background thread that runs cycle
                               detection (DFS) on the RAG every ~4s.
    RecoveryManager.hpp          Deadlock recovery strategies: abort
                               lowest-priority user, preemption, retry.
    Scheduler.hpp                FCFS / Priority / Round Robin /
                               Multilevel Queue ordering for the wait
                               queue, switchable at runtime.
    AgingManager.hpp              Background thread that boosts waiting
                               users' priority every ~3s to prevent
                               starvation.
    TimeoutManager.hpp             Background thread that auto-releases
                               allocations once they've been held past
                               their timeout.
    ReservationManager.hpp / RequestManager.hpp  Request lifecycle:
                               submit, allocate, release, cancel, reserve,
                               extend — the central state machine.
    ResourceManager.hpp / UserManager.hpp  Resource and user CRUD plus
                               resource health states.
    Logger.hpp                    Dedicated async logging thread, writes
                               to logs/resourcesphere.log.
    AnalyticsManager.hpp / Metrics.hpp  Utilization %, average wait /
                               turnaround time, throughput, deadlock and
                               rejection counters.
    CleanupThread.hpp              Background thread that trims old
                               finished requests once history grows large.

  src/core/   UserManager.cpp, ResourceManager.cpp, RequestManager.cpp
              (implementation files for the headers above)
  src/main.cpp   CLI command parser/dispatch table, ASCII visualizers
              (RAG diagrams, matrices), and startup/shutdown wiring for
              every background thread.
  tests/      A small multithreaded integration test exercising
              concurrent submission, contention, waiting, and release.
  logs/       resourcesphere.log, written by the async Logger thread.
  data/       Reserved for future persistence/snapshot support (currently
              unused — state is in-memory only and resets on restart).
```

Note: nothing is saved to disk between runs except the log file. Exiting
or restarting `./rsphere` resets all users, resources, and requests back
to just `system-admin`.
