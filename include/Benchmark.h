#pragma once

#include "Scheduler.h"

#include <vector>
#include <string>
#include <functional>

// ============================================================
//  Benchmark.h — Multi-thread scaling and comparison harness
// ============================================================

namespace tpx {

// ────────────────────────────────────────────────────────────
//  BenchmarkResult — one data point in the scaling table
// ────────────────────────────────────────────────────────────
struct BenchmarkResult {
    uint32_t threads;
    uint32_t tasks;
    double   runtime_ms;
    double   throughput;       // tasks/sec
    double   avg_latency_us;
    double   speedup;
    double   efficiency;       // speedup / threads
    double   utilization_pct;
    TaskType task_type;
    SchedulePolicy policy;
};

// ────────────────────────────────────────────────────────────
//  BenchmarkRunner — orchestrates multi-configuration sweeps
// ────────────────────────────────────────────────────────────
class BenchmarkRunner {
public:
    struct Config {
        uint32_t              num_tasks    = 5000;
        TaskType              task_type    = TaskType::CPU_BOUND;
        SchedulePolicy        policy       = SchedulePolicy::FIFO;
        std::vector<uint32_t> thread_counts = {1, 2, 4, 8, 16};
        bool                  export_csv   = true;
        std::string           csv_path     = "output/benchmark_results.csv";
    };

    explicit BenchmarkRunner(Config cfg);

    // Run full sweep and print results table
    void run();

    const std::vector<BenchmarkResult>& results() const noexcept { return results_; }

private:
    BenchmarkResult run_single(uint32_t threads);
    void            print_table() const;
    void            export_csv()  const;
    void            print_summary() const;

    Config                      cfg_;
    std::vector<BenchmarkResult> results_;
    double                      baseline_ms_ = 0.0; // 1-thread runtime for speedup
};

} // namespace tpx
