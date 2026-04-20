#pragma once

#include "Task.h"
#include "TaskQueue.h"

#include <thread>
#include <vector>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <memory>
#include <chrono>

// ============================================================
//  ThreadPool.h — Fixed-size worker pool with work-stealing
// ============================================================

namespace tpx {

// Per-worker telemetry (lock-free where possible)
struct WorkerStats {
    std::atomic<uint64_t> tasks_executed{0};
    std::atomic<uint64_t> tasks_stolen{0};      // from other queues
    std::atomic<uint64_t> tasks_failed{0};
    std::atomic<uint64_t> total_exec_us{0};     // Σ exec time microseconds
    std::atomic<uint64_t> idle_us{0};           // Σ idle / wait time

    uint32_t worker_id{0};
};

// ────────────────────────────────────────────────────────────
//  Worker — one OS thread attached to a TaskQueue
// ────────────────────────────────────────────────────────────
class Worker {
public:
    explicit Worker(uint32_t id, TaskQueue& queue, std::atomic<bool>& pool_running);

    // Non-copyable, non-movable (owns a thread)
    Worker(const Worker&)            = delete;
    Worker& operator=(const Worker&) = delete;

    void start();
    void join();

    const WorkerStats& stats() const noexcept { return stats_; }
    bool               is_idle()  const noexcept { return idle_.load(std::memory_order_relaxed); }

private:
    void run();

    uint32_t             id_;
    TaskQueue&           queue_;
    std::atomic<bool>&   pool_running_;
    std::thread          thread_;
    WorkerStats          stats_;
    std::atomic<bool>    idle_{true};
};

// ────────────────────────────────────────────────────────────
//  ThreadPool — manages workers + per-pool shared queue
// ────────────────────────────────────────────────────────────
class ThreadPool {
public:
    explicit ThreadPool(uint32_t       num_threads,
                        SchedulePolicy policy   = SchedulePolicy::FIFO,
                        std::size_t    capacity = 0);

    ~ThreadPool();

    // Non-copyable
    ThreadPool(const ThreadPool&)            = delete;
    ThreadPool& operator=(const ThreadPool&) = delete;

    // ── Task submission ──────────────────────────────────────
    TaskID submit(std::function<void()> fn,
                  TaskType   type     = TaskType::CPU_BOUND,
                  Priority   priority = Priority::NORMAL);

    // ── Lifecycle ────────────────────────────────────────────
    void shutdown();                    // graceful — drain queue first
    void shutdown_now();                // immediate — discard pending tasks
    void wait_all();                    // block until queue is empty + all idle

    // ── Introspection ────────────────────────────────────────
    uint32_t    num_threads()   const noexcept { return static_cast<uint32_t>(workers_.size()); }
    uint64_t    submitted()     const noexcept { return task_id_counter_.load(); }
    uint64_t    completed()     const noexcept { return completed_.load(); }
    uint64_t    failed()        const noexcept { return failed_.load(); }
    std::size_t queue_depth()   const noexcept { return queue_.size(); }

    // Aggregate worker stats
    std::vector<const WorkerStats*> worker_stats() const;

    // Utilization ∈ [0,1] — fraction of workers currently busy
    double utilization() const;

    TaskQueue& queue() noexcept { return queue_; }

private:
    static std::atomic<TaskID> task_id_counter_;

    TaskQueue                          queue_;
    std::vector<std::unique_ptr<Worker>> workers_;
    std::atomic<bool>                  running_{true};

    // Pool-level counters (workers call back via lambdas)
    std::atomic<uint64_t>              completed_{0};
    std::atomic<uint64_t>              failed_{0};

    // wait_all() support
    mutable std::mutex                 drain_mutex_;
    std::condition_variable            drain_cv_;
};

} // namespace tpx
