#pragma once

#include "Task.h"

#include <queue>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <atomic>
#include <optional>
#include <functional>
#include <string>

// ============================================================
//  TaskQueue.h — Thread-safe, policy-aware task queue
// ============================================================

namespace tpx {

// ── Scheduling policy ─────────────────────────────────────────
enum class SchedulePolicy {
    FIFO,           // First-in, first-out
    PRIORITY,       // Max-heap on effective_priority()
    ROUND_ROBIN     // Equal-share slot rotation
};

// ────────────────────────────────────────────────────────────
//  TaskQueue — multiple producers, multiple consumers
//  Supports pluggable scheduling policies at construction time.
// ────────────────────────────────────────────────────────────
class TaskQueue {
public:
    explicit TaskQueue(SchedulePolicy policy = SchedulePolicy::FIFO,
                       std::size_t    capacity = 0);   // 0 = unbounded

    // ── Producer API ─────────────────────────────────────────
    bool push(TaskPtr task);                           // non-blocking push
    void push_blocking(TaskPtr task);                  // blocks if at capacity

    // ── Consumer API ─────────────────────────────────────────
    // Blocks until a task is available or the queue is shut down.
    std::optional<TaskPtr> pop();

    // Non-blocking try_pop (used by work-stealing stealers)
    std::optional<TaskPtr> try_pop();

    // ── Lifecycle ────────────────────────────────────────────
    void shutdown();
    bool is_shutdown() const noexcept;

    // ── Introspection ────────────────────────────────────────
    std::size_t size() const noexcept;
    bool        empty() const noexcept;
    SchedulePolicy policy() const noexcept { return policy_; }

    // Aging pass: bumps age on all PENDING tasks to prevent starvation
    void age_tasks();

    // Total tasks ever enqueued (for metrics)
    uint64_t total_enqueued() const noexcept {
        return total_enqueued_.load(std::memory_order_relaxed);
    }

private:
    // ── Internal storage ─────────────────────────────────────
    // FIFO / Round-Robin backed by deque
    std::deque<TaskPtr> fifo_queue_;

    // Priority backed by vector (std::priority_queue comparator)
    struct PriorityCompare {
        bool operator()(const TaskPtr& a, const TaskPtr& b) const noexcept {
            return a->effective_priority() < b->effective_priority(); // max-heap
        }
    };
    std::priority_queue<TaskPtr, std::vector<TaskPtr>, PriorityCompare> prio_queue_;

    // ── Synchronization ──────────────────────────────────────
    mutable std::mutex          mutex_;
    std::condition_variable     not_empty_cv_;
    std::condition_variable     not_full_cv_;

    // ── Configuration ────────────────────────────────────────
    SchedulePolicy              policy_;
    std::size_t                 capacity_;   // 0 = unlimited

    // ── State ────────────────────────────────────────────────
    std::atomic<bool>           shutdown_{false};
    std::atomic<uint64_t>       total_enqueued_{0};

    // ── Helpers ──────────────────────────────────────────────
    void   internal_push(TaskPtr task);   // caller holds lock
    TaskPtr internal_pop();               // caller holds lock; returns nullptr if empty
    bool    internal_empty() const;       // caller holds lock
    std::size_t internal_size() const;    // caller holds lock
};

} // namespace tpx
