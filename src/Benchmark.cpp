#include "Benchmark.h"
#include "Terminal.h"

#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <filesystem>
#include <cmath>

// ============================================================
//  Benchmark.cpp — Scaling sweep + CSV export
// ============================================================

namespace tpx {

static const char* task_type_str(TaskType t) {
    switch (t) {
        case TaskType::CPU_BOUND: return "CPU_BOUND";
        case TaskType::IO_BOUND:  return "IO_BOUND";
        case TaskType::MIXED:     return "MIXED";
    }
    return "UNKNOWN";
}

static const char* policy_str(SchedulePolicy p) {
    switch (p) {
        case SchedulePolicy::FIFO:        return "FIFO";
        case SchedulePolicy::PRIORITY:    return "PRIORITY";
        case SchedulePolicy::ROUND_ROBIN: return "ROUND_ROBIN";
    }
    return "UNKNOWN";
}

BenchmarkRunner::BenchmarkRunner(Config cfg) : cfg_(std::move(cfg)) {}

// ── Single configuration run ──────────────────────────────────

BenchmarkResult BenchmarkRunner::run_single(uint32_t threads) {
    SchedulerConfig sc;
    sc.num_threads   = threads;
    sc.num_tasks     = cfg_.num_tasks;
    sc.task_type     = cfg_.task_type;
    sc.policy        = cfg_.policy;
    sc.show_progress = false;   // suppress inner bar; outer loop shows progress

    Scheduler sched(sc);
    Metrics   m = sched.run();
    sched.shutdown();

    BenchmarkResult r;
    r.threads       = threads;
    r.tasks         = cfg_.num_tasks;
    r.runtime_ms    = m.runtime_ms;
    r.throughput    = m.throughput;
    r.avg_latency_us= m.avg_latency_us;
    r.speedup       = 1.0;   // set after baseline is established
    r.efficiency    = 1.0;
    r.utilization_pct = m.utilization_pct;
    r.task_type     = cfg_.task_type;
    r.policy        = cfg_.policy;
    return r;
}

// ── Full sweep ────────────────────────────────────────────────

void BenchmarkRunner::run() {
    using namespace term;

    std::cout << "\n";
    divider("BENCHMARK SWEEP", "═", 62);
    std::cout << "  Tasks    : " << color::BOLD << cfg_.num_tasks  << color::RESET << "\n"
              << "  Workload : " << color::BOLD << task_type_str(cfg_.task_type) << color::RESET << "\n"
              << "  Policy   : " << color::BOLD << policy_str(cfg_.policy) << color::RESET << "\n";
    divider("", "─", 62);

    results_.clear();
    results_.reserve(cfg_.thread_counts.size());

    for (uint32_t tc : cfg_.thread_counts) {
        std::cout << info("Running with " + std::to_string(tc) + " thread(s)...") << "\n";

        // Live mini-progress during each run
        BenchmarkResult r = run_single(tc);

        // First run establishes baseline
        if (results_.empty()) {
            baseline_ms_ = r.runtime_ms;
        }

        r.speedup    = (r.runtime_ms > 0) ? (baseline_ms_ / r.runtime_ms) : 1.0;
        r.efficiency = (tc > 0) ? (r.speedup / tc) : 1.0;

        results_.push_back(r);

        std::cout << ok("  Done — "
            + fmt_ms(r.runtime_ms) + "  |  "
            + fmt_throughput(r.throughput)
            + "  |  speedup " + [&]{
                std::ostringstream o; o << std::fixed << std::setprecision(2) << r.speedup << "x"; return o.str(); }()
            ) << "\n";
    }

    print_table();
    print_summary();

    if (cfg_.export_csv) export_csv();
}

// ── Results table ─────────────────────────────────────────────

void BenchmarkRunner::print_table() const {
    using namespace term;

    std::cout << "\n";
    divider("SCALING RESULTS", "═", 62);

    // Header
    std::cout << color::BOLD
              << std::left
              << std::setw(9)  << "Threads"
              << std::setw(12) << "Runtime"
              << std::setw(16) << "Throughput"
              << std::setw(10) << "Speedup"
              << std::setw(10) << "Efficiency"
              << std::setw(10) << "Util%"
              << color::RESET << "\n";

    divider("", "─", 62);

    for (const auto& r : results_) {
        // Color-code efficiency
        const char* eff_color =
            (r.efficiency >= 0.8) ? color::GREEN :
            (r.efficiency >= 0.5) ? color::YELLOW : color::RED;

        std::ostringstream speedup_str, eff_str;
        speedup_str << std::fixed << std::setprecision(2) << r.speedup << "x";
        eff_str     << std::fixed << std::setprecision(1) << (r.efficiency * 100.0) << "%";

        std::cout << std::left
                  << color::CYAN  << std::setw(9)  << r.threads        << color::RESET
                  << std::setw(12) << fmt_ms(r.runtime_ms)
                  << std::setw(16) << fmt_throughput(r.throughput)
                  << color::YELLOW << std::setw(10) << speedup_str.str() << color::RESET
                  << eff_color     << std::setw(10) << eff_str.str()     << color::RESET
                  << std::fixed << std::setprecision(1) << r.utilization_pct << "%"
                  << "\n";
    }
    divider("", "─", 62);
}

// ── Summary ───────────────────────────────────────────────────

void BenchmarkRunner::print_summary() const {
    using namespace term;

    if (results_.empty()) return;

    // Best result by throughput
    auto best = std::max_element(results_.begin(), results_.end(),
        [](const BenchmarkResult& a, const BenchmarkResult& b){
            return a.throughput < b.throughput;
        });

    std::cout << "\n";
    divider("INSIGHTS", "─", 62);

    auto print_kv = [](const std::string& key, const std::string& val,
                       const char* val_color = term::color::WHITE) {
        std::cout << color::GRAY << "  " << std::left << std::setw(26) << (key + " :")
                  << color::RESET << val_color << color::BOLD << val << color::RESET << "\n";
    };

    {
        std::ostringstream o;
        o << std::fixed << std::setprecision(2) << best->speedup << "x";
        print_kv("Peak speedup", o.str(), color::GREEN);
    }
    print_kv("Best configuration",
        std::to_string(best->threads) + " threads", color::CYAN);
    print_kv("Peak throughput", fmt_throughput(best->throughput), color::YELLOW);
    {
        std::ostringstream o;
        o << std::fixed << std::setprecision(1) << (best->efficiency * 100.0) << "%";
        print_kv("Scaling efficiency", o.str(),
            best->efficiency >= 0.7 ? color::GREEN : color::YELLOW);
    }

    // Amdahl's law estimate
    if (results_.size() >= 2) {
        // p = (1/S - 1) / (1/N - 1)  where S=speedup, N=threads
        double S = best->speedup;
        double N = best->threads;
        if (S > 1.0 && N > 1.0) {
            double p = (1.0/S - 1.0) / (1.0/N - 1.0);
            p = std::max(0.0, std::min(1.0, p));
            std::ostringstream o;
            o << std::fixed << std::setprecision(1) << (p * 100.0) << "% parallelizable";
            print_kv("Amdahl parallel fraction", o.str(), color::MAGENTA);
        }
    }

    divider("", "─", 62);
    std::cout << "\n";
}

// ── CSV export ────────────────────────────────────────────────

void BenchmarkRunner::export_csv() const {
    using namespace term;

    try {
        std::filesystem::create_directories(std::filesystem::path(cfg_.csv_path).parent_path());
    } catch (...) {}

    std::ofstream f(cfg_.csv_path);
    if (!f.is_open()) {
        std::cerr << err("Failed to open CSV: " + cfg_.csv_path) << "\n";
        return;
    }

    f << "threads,tasks,runtime_ms,throughput_tasks_per_sec,"
         "avg_latency_us,speedup,efficiency_pct,utilization_pct,"
         "task_type,policy\n";

    for (const auto& r : results_) {
        f << r.threads         << ","
          << r.tasks           << ","
          << std::fixed << std::setprecision(3) << r.runtime_ms       << ","
          << std::fixed << std::setprecision(1) << r.throughput        << ","
          << std::fixed << std::setprecision(2) << r.avg_latency_us    << ","
          << std::fixed << std::setprecision(4) << r.speedup           << ","
          << std::fixed << std::setprecision(2) << (r.efficiency*100)  << ","
          << std::fixed << std::setprecision(2) << r.utilization_pct   << ","
          << task_type_str(r.task_type)  << ","
          << policy_str(r.policy)        << "\n";
    }

    std::cout << ok("CSV exported → " + cfg_.csv_path) << "\n\n";
}

} // namespace tpx
