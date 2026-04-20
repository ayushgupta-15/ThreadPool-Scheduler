#pragma once

#include <functional>
#include <chrono>
#include <atomic>
#include <string>
#include <memory>

// ============================================================
//  Task.h — Core task abstraction for the scheduler runtime
// ============================================================

namespace tpx {

// ── Task type determines simulated workload behavior ──────────
enum class TaskType {
    CPU_BOUND,   // Prime sieve, Fibonacci, matrix mul
    IO_BOUND,    // Simulated disk / network latency
    MIXED        // CPU burst followed by IO wait
};

// ── Scheduling priority (higher = more urgent) ───────────────
enum class Priority : int {
    LOW      = 0,
    NORMAL   = 5,
    HIGH     = 10,
    CRITICAL = 20
};

// ── Task state machine ────────────────────────────────────────
enum class TaskState {
    PENDING,
    RUNNING,
    COMPLETED,
    FAILED,
    RETRYING
};

using TaskID   = uint64_t;
using Clock    = std::chrono::steady_clock;
using TimePoint = Clock::time_point;
using Duration  = std::chrono::microseconds;

// ────────────────────────────────────────────────────────────
//  Task — unit of work submitted to the scheduler
// ────────────────────────────────────────────────────────────
struct Task {
    TaskID                     id;
    std::function<void()>      fn;           // callable payload
    TaskType                   type     = TaskType::CPU_BOUND;
    Priority                   priority = Priority::NORMAL;
    TaskState                  state    = TaskState::PENDING;

    int                        max_retries = 2;
    int                        retry_count = 0;

    TimePoint                  submit_time;  // when enqueued
    TimePoint                  start_time;   // when thread picked it up
    TimePoint                  end_time;     // when execution finished

    // Priority aging — incremented each scheduling pass to avoid starvation
    mutable std::atomic<int>   age{0};

    // Effective priority = base + age bonus
    int effective_priority() const noexcept {
        return static_cast<int>(priority) + age.load(std::memory_order_relaxed) / 10;
    }

    Duration queue_wait() const noexcept {
        return std::chrono::duration_cast<Duration>(start_time - submit_time);
    }

    Duration exec_time() const noexcept {
        return std::chrono::duration_cast<Duration>(end_time - start_time);
    }

    // Comparator for priority queue (max-heap)
    bool operator<(const Task& o) const noexcept {
        return effective_priority() < o.effective_priority();
    }
};

using TaskPtr = std::shared_ptr<Task>;

} // namespace tpx
