#include "Scheduler.h"
#include "Benchmark.h"
#include "Terminal.h"

#include <iostream>
#include <sstream>
#include <iomanip>
#include <string>
#include <cstring>
#include <csignal>
#include <atomic>
#include <thread>
#include <cstdlib>

// ============================================================
//  main.cpp — CLI frontend for the ThreadPool Scheduler
//
//  Usage examples:
//    ./scheduler --threads 8 --tasks 10000
//    ./scheduler --threads 8 --tasks 10000 --benchmark
//    ./scheduler --threads 4 --tasks 5000 --policy priority
//    ./scheduler --threads 8 --task-type io
//    ./scheduler --threads 16 --benchmark --tasks 5000 --export-csv
// ============================================================

// ── Global interrupt flag (SIGINT / Ctrl+C) ───────────────────
static std::atomic<bool> g_interrupted{false};

static void sig_handler(int) {
    g_interrupted.store(true, std::memory_order_release);
    // Print on next line after progress bar
    std::cout << "\n" << tpx::term::warn("Interrupt received — shutting down gracefully…") << "\n";
}

// ── CLI helpers ───────────────────────────────────────────────
static void print_usage(const char* prog) {
    using namespace tpx::term;
    std::cout << "\n" << hdr("ThreadPool Task Scheduler v1.0") << "\n\n"
        << color::BOLD << "USAGE\n" << color::RESET
        << "  " << prog << " [options]\n\n"
        << color::BOLD << "OPTIONS\n" << color::RESET
        << "  --threads  <N>          Number of worker threads  (default: hw concurrency)\n"
        << "  --tasks    <N>          Number of tasks to submit  (default: 1000)\n"
        << "  --policy   <fifo|priority|roundrobin>  Scheduling policy (default: fifo)\n"
        << "  --task-type <cpu|io|mixed>             Task workload type (default: cpu)\n"
        << "  --benchmark             Run scaling sweep (1→2→4→8→16 threads)\n"
        << "  --export-csv            Save benchmark results to output/benchmark_results.csv\n"
        << "  --no-progress           Suppress live progress bar\n"
        << "  --help                  Show this message\n\n"
        << color::BOLD << "EXAMPLES\n" << color::RESET
        << "  " << prog << " --threads 8 --tasks 10000\n"
        << "  " << prog << " --threads 8 --tasks 10000 --policy priority\n"
        << "  " << prog << " --threads 16 --benchmark --tasks 5000\n"
        << "  " << prog << " --threads 4 --task-type mixed --benchmark\n\n";
}

static std::string arg_next(int& i, int argc, char** argv) {
    if (++i >= argc) {
        std::cerr << tpx::term::err("Expected argument after '" + std::string(argv[i-1]) + "'\n");
        std::exit(1);
    }
    return argv[i];
}

static void print_metrics(const tpx::Metrics& m, const std::string& label = "") {
    using namespace tpx::term;

    if (!label.empty()) std::cout << "\n" << hdr(label) << "\n";
    divider("", "─", 50);

    auto kv = [](const std::string& k, const std::string& v,
                 const char* vc = color::WHITE) {
        std::cout << color::GRAY << "  " << std::left << std::setw(26) << (k + " :")
                  << color::RESET << color::BOLD << vc << v << color::RESET << "\n";
    };

    kv("Threads used",        std::to_string(m.num_threads),          color::CYAN);
    kv("Total tasks",         std::to_string(m.total_tasks),          color::WHITE);
    kv("Completed",           std::to_string(m.completed),            color::GREEN);
    if (m.failed > 0)
        kv("Failed",          std::to_string(m.failed),               color::RED);
    kv("Runtime",             fmt_ms(m.runtime_ms),                   color::YELLOW);
    kv("Throughput",          fmt_throughput(m.throughput),            color::YELLOW);
    kv("Avg task latency",    fmt_latency(m.avg_latency_us),          color::WHITE);
    kv("Thread utilization",  [&]{ std::ostringstream o;
        o << std::fixed << std::setprecision(1) << m.utilization_pct << "%"; return o.str(); }(),
        m.utilization_pct >= 70 ? color::GREEN : color::YELLOW);

    if (m.speedup > 1.0) {
        std::ostringstream s, e;
        s << std::fixed << std::setprecision(2) << m.speedup << "x";
        e << std::fixed << std::setprecision(1) << (m.efficiency * 100.0) << "%";
        kv("Speedup vs 1 thread", s.str(), color::GREEN);
        kv("Scaling efficiency",  e.str(),
            m.efficiency >= 0.7 ? color::GREEN : color::YELLOW);
    }

    divider("", "─", 50);
}

// ── Entry point ───────────────────────────────────────────────
int main(int argc, char** argv) {
    using namespace tpx;
    using namespace term;

    // Register signal handler
    std::signal(SIGINT, sig_handler);

    // ── Parse CLI ────────────────────────────────────────────
    SchedulerConfig  sched_cfg;
    BenchmarkRunner::Config bench_cfg;

    bool do_benchmark = false;
    bool export_csv   = false;

    sched_cfg.num_threads   = std::thread::hardware_concurrency();
    sched_cfg.num_tasks     = 1000;
    sched_cfg.show_progress = true;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];

        if (a == "--help" || a == "-h") {
            print_usage(argv[0]);
            return 0;
        }
        else if (a == "--threads")  { sched_cfg.num_threads  = std::stoul(arg_next(i, argc, argv)); }
        else if (a == "--tasks")    { sched_cfg.num_tasks     = std::stoul(arg_next(i, argc, argv)); }
        else if (a == "--benchmark"){ do_benchmark = true; }
        else if (a == "--export-csv"){ export_csv = true; }
        else if (a == "--no-progress") { sched_cfg.show_progress = false; }
        else if (a == "--policy") {
            std::string p = arg_next(i, argc, argv);
            if (p == "priority")    sched_cfg.policy = SchedulePolicy::PRIORITY;
            else if (p == "roundrobin" || p == "rr")
                                    sched_cfg.policy = SchedulePolicy::ROUND_ROBIN;
            else                    sched_cfg.policy = SchedulePolicy::FIFO;
        }
        else if (a == "--task-type") {
            std::string t = arg_next(i, argc, argv);
            if (t == "io")         sched_cfg.task_type = TaskType::IO_BOUND;
            else if (t == "mixed") sched_cfg.task_type = TaskType::MIXED;
            else                   sched_cfg.task_type = TaskType::CPU_BOUND;
        }
        else {
            std::cerr << warn("Unknown option: " + a + " (ignored)\n");
        }
    }

    // ── Banner ───────────────────────────────────────────────
    std::cout << "\n";
    divider("ThreadPool Task Scheduler", "═", 62);
    std::cout << color::GRAY
              << "  High-Performance C++17 Runtime Engine\n"
              << "  Multi-thread · Lock-free metrics · Priority scheduling\n"
              << color::RESET;
    divider("", "═", 62);
    std::cout << "\n";

    if (do_benchmark) {
        // ── Benchmark sweep ──────────────────────────────────
        bench_cfg.num_tasks    = sched_cfg.num_tasks;
        bench_cfg.task_type    = sched_cfg.task_type;
        bench_cfg.policy       = sched_cfg.policy;
        bench_cfg.export_csv   = export_csv;
        bench_cfg.thread_counts= {1, 2, 4, 8, 16};

        // Cap thread counts to something sensible on small machines
        uint32_t hw = std::thread::hardware_concurrency();
        bench_cfg.thread_counts.erase(
            std::remove_if(bench_cfg.thread_counts.begin(), bench_cfg.thread_counts.end(),
                [hw](uint32_t t){ return t > hw * 2; }),
            bench_cfg.thread_counts.end()
        );
        // Always include 1
        if (bench_cfg.thread_counts.empty() || bench_cfg.thread_counts[0] != 1)
            bench_cfg.thread_counts.insert(bench_cfg.thread_counts.begin(), 1);

        if (g_interrupted.load()) { std::cout << "\n"; return 130; }

        BenchmarkRunner runner(bench_cfg);
        runner.run();

    } else {
        // ── Single run ───────────────────────────────────────
        std::cout << ok("Starting thread pool with "
            + std::to_string(sched_cfg.num_threads) + " worker(s)") << "\n"
                  << ok("Submitting " + std::to_string(sched_cfg.num_tasks) + " tasks") << "\n\n";

        if (g_interrupted.load()) { std::cout << "\n"; return 130; }

        Scheduler sched(sched_cfg);
        Metrics   m = sched.run();
        sched.shutdown();

        if (g_interrupted.load()) {
            std::cout << warn("Run interrupted — partial results shown") << "\n";
        }

        std::cout << "\n" << ok("All tasks completed") << "\n";
        print_metrics(m, "RESULTS");
    }

    std::cout << "\n";
    return 0;
}
