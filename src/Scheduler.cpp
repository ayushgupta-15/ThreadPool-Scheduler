#include "Scheduler.h"
#include "Terminal.h"

#include <iostream>
#include <sstream>
#include <iomanip>
#include <numeric>
#include <algorithm>
#include <cmath>
#include <thread>
#include <chrono>

// ============================================================
//  Scheduler.cpp — Workload generators + orchestration
// ============================================================

namespace tpx {

// ────────────────────────────────────────────────────────────
//  Workload generators
// ────────────────────────────────────────────────────────────
namespace workloads {

// Sieve of Eratosthenes over a small range — measurable CPU work
static bool is_prime(uint64_t n) noexcept {
    if (n < 2) return false;
    if (n < 4) return true;
    if (n % 2 == 0 || n % 3 == 0) return false;
    for (uint64_t i = 5; i * i <= n; i += 6) {
        if (n % i == 0 || n % (i + 2) == 0) return false;
    }
    return true;
}

static uint64_t count_primes(uint64_t limit) noexcept {
    uint64_t cnt = 0;
    for (uint64_t i = 2; i <= limit; ++i) cnt += is_prime(i) ? 1 : 0;
    return cnt;
}

// Iterative Fibonacci to avoid stack overflow at large n
static uint64_t fibonacci(uint32_t n) noexcept {
    if (n <= 1) return n;
    uint64_t a = 0, b = 1;
    for (uint32_t i = 2; i <= n; ++i) { uint64_t t = a + b; a = b; b = t; }
    return b;
}

// Tiny matrix multiply to stress memory bandwidth
static void matrix_mul_small() noexcept {
    constexpr int N = 32;
    static thread_local float A[N][N], B[N][N], C[N][N];
    for (int i = 0; i < N; ++i)
        for (int j = 0; j < N; ++j) {
            A[i][j] = static_cast<float>(i + j + 1);
            B[i][j] = static_cast<float>(i - j + 1);
            C[i][j] = 0.f;
        }
    for (int i = 0; i < N; ++i)
        for (int k = 0; k < N; ++k)
            for (int j = 0; j < N; ++j)
                C[i][j] += A[i][k] * B[k][j];
    // Prevent optimisation
    volatile float sink = C[N/2][N/2];
    (void)sink;
}

std::function<void()> cpu_bound(int seed) {
    return [seed]() {
        int mode = seed % 3;
        if (mode == 0) {
            // Count primes in a heavier range
            volatile auto r = count_primes(2000 + (seed % 1000)); (void)r;
        } else if (mode == 1) {
            // Multiple fibonacci calls
            volatile uint64_t r = 0;
            for (int k = 30; k < 42; ++k) r += fibonacci(k); (void)r;
        } else {
            // Repeat matrix mul several times
            for (int rep = 0; rep < 4; ++rep) matrix_mul_small();
        }
    };
}

std::function<void()> io_bound() {
    return []() {
        // Simulate mixed disk/network latency: 1–5 ms
        std::this_thread::sleep_for(std::chrono::microseconds(1000 + (std::rand() % 4000)));
    };
}

std::function<void()> mixed(int seed) {
    return [seed]() {
        // CPU burst
        volatile auto r = count_primes(1000 + (seed % 500)); (void)r;
        // IO wait
        std::this_thread::sleep_for(std::chrono::microseconds(1000 + (std::rand() % 2000)));
    };
}

std::function<void()> make(TaskType t, int seed) {
    switch (t) {
        case TaskType::CPU_BOUND: return cpu_bound(seed);
        case TaskType::IO_BOUND:  return io_bound();
        case TaskType::MIXED:     return mixed(seed);
    }
    return cpu_bound(seed);
}

} // namespace workloads

// ────────────────────────────────────────────────────────────
//  Scheduler
// ────────────────────────────────────────────────────────────

Scheduler::Scheduler(SchedulerConfig cfg)
    : cfg_(std::move(cfg))
    , pool_(cfg_.num_threads, cfg_.policy)
{
    exec_times_us_.reserve(cfg_.num_tasks);
    queue_wait_us_.reserve(cfg_.num_tasks);
}

Scheduler::~Scheduler() {
    pool_.shutdown();
}

TaskID Scheduler::submit(std::function<void()> fn, TaskType type, Priority priority) {
    return pool_.submit(std::move(fn), type, priority);
}

void Scheduler::render_progress(uint64_t done, uint64_t total) {
    term::render_progress_bar(done, total);
}

Metrics Scheduler::run() {
    using namespace std::chrono;
    using term::color::GREEN;
    using term::color::RESET;
    using term::color::CYAN;
    using term::color::BOLD;

    auto wall_start = Clock::now();

    // Reserve vectors upfront (avoid realloc under lock)
    exec_times_us_.clear();
    queue_wait_us_.clear();

    std::atomic<uint64_t> done_count{0};
    const uint64_t        total = cfg_.num_tasks;

    // ── Submit all tasks ──────────────────────────────────────
    for (uint32_t i = 0; i < total; ++i) {
        // Determine priority for priority-queue mode
        Priority prio = Priority::NORMAL;
        if (cfg_.policy == SchedulePolicy::PRIORITY) {
            int r = i % 10;
            if (r < 5)      prio = Priority::LOW;
            else if (r < 8) prio = Priority::NORMAL;
            else if (r < 9) prio = Priority::HIGH;
            else            prio = Priority::CRITICAL;
        }

        auto fn = workloads::make(cfg_.task_type, static_cast<int>(i));
        uint32_t task_index = i;

        pool_.submit([this, fn = std::move(fn), &done_count, total]() mutable {
            auto t0 = Clock::now();
            fn();
            auto t1 = Clock::now();

            double exec_us = duration_cast<microseconds>(t1 - t0).count();
            {
                std::lock_guard<std::mutex> lock(metrics_mutex_);
                exec_times_us_.push_back(exec_us);
            }

            uint64_t d = done_count.fetch_add(1, std::memory_order_acq_rel) + 1;
            completed_count_.fetch_add(1, std::memory_order_relaxed);
        }, cfg_.task_type, prio);

        // Throttle progress rendering (every 1% or every 100 tasks)
        if (cfg_.show_progress && (i % std::max(1u, static_cast<uint32_t>(total / 100)) == 0)) {
            render_progress(done_count.load(), total);
        }
    }

    // ── Wait for completion ───────────────────────────────────
    uint64_t prev_done = 0;
    while (true) {
        uint64_t d = done_count.load(std::memory_order_acquire);
        if (cfg_.show_progress && d != prev_done) {
            render_progress(d, total);
            prev_done = d;
        }
        if (d >= total) break;
        std::this_thread::sleep_for(milliseconds(5));
    }

    if (cfg_.show_progress) {
        render_progress(total, total);
        std::cout << "\n";
    }

    auto wall_end = Clock::now();
    double runtime_ms = duration_cast<microseconds>(wall_end - wall_start).count() / 1000.0;

    // ── Compute metrics ───────────────────────────────────────
    Metrics m;
    m.total_tasks  = total;
    m.completed    = completed_count_.load();
    m.failed       = failed_count_.load();
    m.runtime_ms   = runtime_ms;
    m.throughput   = (runtime_ms > 0) ? (m.completed * 1000.0 / runtime_ms) : 0.0;
    m.num_threads  = cfg_.num_threads;

    if (!exec_times_us_.empty()) {
        double sum = 0;
        for (double v : exec_times_us_) sum += v;
        m.avg_latency_us = sum / static_cast<double>(exec_times_us_.size());
    }

    // Worker utilization
    double total_exec_us = 0, total_wall_us = runtime_ms * 1000.0;
    for (const auto* ws : pool_.worker_stats()) {
        total_exec_us += static_cast<double>(ws->total_exec_us.load());
    }
    double theoretical_max = total_wall_us * cfg_.num_threads;
    m.utilization_pct = (theoretical_max > 0)
        ? std::min(100.0, total_exec_us / theoretical_max * 100.0) : 0.0;

    return m;
}

void Scheduler::shutdown() {
    pool_.shutdown();
}

} // namespace tpx
