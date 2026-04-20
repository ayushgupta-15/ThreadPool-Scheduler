#pragma once

#include "ThreadPool.h"
#include "Task.h"

#include <string>
#include <vector>
#include <atomic>
#include <mutex>
#include <chrono>
#include <functional>

// ============================================================
//  Scheduler.h — High-level orchestrator / submission facade
// ============================================================

namespace tpx {

// ── Workload factory — builds task payloads by type ──────────
namespace workloads {
    std::function<void()> cpu_bound(int seed = 0);
    std::function<void()> io_bound();
    std::function<void()> mixed(int seed = 0);
    std::function<void()> make(TaskType t, int seed = 0);
} // namespace workloads

// ── Scheduler configuration ──────────────────────────────────
struct SchedulerConfig {
    uint32_t       num_threads  = std::thread::hardware_concurrency();
    uint32_t       num_tasks    = 1000;
    TaskType       task_type    = TaskType::CPU_BOUND;
    SchedulePolicy policy       = SchedulePolicy::FIFO;
    bool           benchmark    = false;
    bool           show_progress= true;
};

// ────────────────────────────────────────────────────────────
//  Metrics — runtime telemetry snapshot
// ────────────────────────────────────────────────────────────
struct Metrics {
    uint64_t   total_tasks      = 0;
    uint64_t   completed        = 0;
    uint64_t   failed           = 0;
    double     runtime_ms       = 0.0;
    double     throughput       = 0.0;  // tasks / second
    double     avg_latency_us   = 0.0;  // avg exec time per task
    double     avg_queue_wait_us= 0.0;  // avg time in queue
    double     utilization_pct  = 0.0;  // % threads busy on avg
    double     speedup          = 1.0;  // vs single-thread baseline
    double     efficiency       = 1.0;  // speedup / num_threads
    uint32_t   num_threads      = 1;
};

// ────────────────────────────────────────────────────────────
//  Scheduler — orchestrates submission, progress, teardown
// ────────────────────────────────────────────────────────────
class Scheduler {
public:
    explicit Scheduler(SchedulerConfig cfg);
    ~Scheduler();

    // Run a full workload and return metrics
    Metrics run();

    // Submit a custom task (for user-driven usage)
    TaskID submit(std::function<void()> fn,
                  TaskType   type     = TaskType::CPU_BOUND,
                  Priority   priority = Priority::NORMAL);

    void shutdown();

    const SchedulerConfig& config() const noexcept { return cfg_; }

private:
    void render_progress(uint64_t done, uint64_t total);

    SchedulerConfig cfg_;
    ThreadPool      pool_;

    // Per-task timing accumulators (protected by mutex for rare updates)
    std::mutex              metrics_mutex_;
    std::vector<double>     exec_times_us_;     // μs per task
    std::vector<double>     queue_wait_us_;
    std::atomic<uint64_t>   completed_count_{0};
    std::atomic<uint64_t>   failed_count_{0};
};

} // namespace tpx
