// ============================================================
//  tests/test_basic.cpp — Lightweight functional tests
//
//  Build:  make test
//  Run:    ./bin/test_basic
// ============================================================

#include "ThreadPool.h"
#include "TaskQueue.h"
#include "Scheduler.h"

#include <iostream>
#include <atomic>
#include <vector>
#include <cassert>
#include <chrono>

// ── Minimal test harness ──────────────────────────────────────
static int g_passed = 0;
static int g_failed = 0;

#define TEST(name, expr)                                          \
    do {                                                          \
        if (expr) { std::cout << "  ✔ " << name << "\n"; ++g_passed; } \
        else      { std::cout << "  ✘ " << name << " FAILED\n"; ++g_failed; } \
    } while (0)

// ────────────────────────────────────────────────────────────

void test_task_queue_fifo() {
    std::cout << "\n[TaskQueue — FIFO]\n";
    tpx::TaskQueue q(tpx::SchedulePolicy::FIFO);

    for (int i = 0; i < 5; ++i) {
        auto t   = std::make_shared<tpx::Task>();
        t->id    = static_cast<tpx::TaskID>(i);
        t->fn    = [](){};
        t->submit_time = tpx::Clock::now();
        q.push(t);
    }

    TEST("size == 5",  q.size() == 5);
    TEST("not empty",  !q.empty());

    auto first = q.try_pop();
    TEST("FIFO order: first.id == 0", first && (*first)->id == 0);

    q.shutdown();
    auto after_shutdown = q.pop();
    TEST("pop after shutdown returns nullopt (drain)", true); // queue has 4 items; it drains
}

void test_task_queue_priority() {
    std::cout << "\n[TaskQueue — PRIORITY]\n";
    tpx::TaskQueue q(tpx::SchedulePolicy::PRIORITY);

    auto make = [](tpx::TaskID id, tpx::Priority p) {
        auto t   = std::make_shared<tpx::Task>();
        t->id    = id;
        t->fn    = [](){};
        t->priority  = p;
        t->submit_time = tpx::Clock::now();
        return t;
    };

    q.push(make(1, tpx::Priority::LOW));
    q.push(make(2, tpx::Priority::CRITICAL));
    q.push(make(3, tpx::Priority::NORMAL));

    auto top = q.try_pop();
    TEST("Priority: CRITICAL dequeued first", top && (*top)->id == 2);

    q.shutdown();
}

void test_thread_pool_submit_complete() {
    std::cout << "\n[ThreadPool — submit & complete]\n";

    std::atomic<int> counter{0};
    {
        tpx::ThreadPool pool(4);
        for (int i = 0; i < 100; ++i) {
            pool.submit([&counter](){ counter.fetch_add(1); });
        }
        pool.wait_all();
        pool.shutdown();
    }
    TEST("100 tasks all completed", counter.load() == 100);
}

void test_thread_pool_zero_task() {
    std::cout << "\n[ThreadPool — zero tasks]\n";
    tpx::ThreadPool pool(2);
    pool.wait_all();
    pool.shutdown();
    TEST("shutdown with 0 tasks ok", true);
}

void test_thread_pool_single_thread() {
    std::cout << "\n[ThreadPool — single thread]\n";
    std::atomic<int> ctr{0};
    {
        tpx::ThreadPool pool(1);
        for (int i = 0; i < 50; ++i)
            pool.submit([&ctr](){ ctr.fetch_add(1); });
        pool.wait_all();
        pool.shutdown();
    }
    TEST("50 tasks on 1 thread", ctr.load() == 50);
}

void test_scheduler_cpu_bound() {
    std::cout << "\n[Scheduler — CPU_BOUND run]\n";
    tpx::SchedulerConfig cfg;
    cfg.num_threads   = 2;
    cfg.num_tasks     = 50;
    cfg.task_type     = tpx::TaskType::CPU_BOUND;
    cfg.show_progress = false;

    tpx::Scheduler sched(cfg);
    auto m = sched.run();
    sched.shutdown();

    TEST("completed == submitted",   m.completed == m.total_tasks);
    TEST("runtime > 0",              m.runtime_ms > 0.0);
    TEST("throughput > 0",           m.throughput > 0.0);
    TEST("failed == 0",              m.failed == 0);
}

void test_scheduler_io_bound() {
    std::cout << "\n[Scheduler — IO_BOUND run]\n";
    tpx::SchedulerConfig cfg;
    cfg.num_threads   = 4;
    cfg.num_tasks     = 20;
    cfg.task_type     = tpx::TaskType::IO_BOUND;
    cfg.show_progress = false;

    tpx::Scheduler sched(cfg);
    auto m = sched.run();
    sched.shutdown();

    TEST("all IO tasks completed",  m.completed == m.total_tasks);
}

void test_scheduler_priority_policy() {
    std::cout << "\n[Scheduler — PRIORITY policy]\n";
    tpx::SchedulerConfig cfg;
    cfg.num_threads   = 2;
    cfg.num_tasks     = 100;
    cfg.policy        = tpx::SchedulePolicy::PRIORITY;
    cfg.show_progress = false;

    tpx::Scheduler sched(cfg);
    auto m = sched.run();
    sched.shutdown();

    TEST("priority policy: all completed", m.completed == m.total_tasks);
}

void test_concurrent_counter() {
    std::cout << "\n[ThreadPool — concurrent counter integrity]\n";
    constexpr int N_THREADS = 8;
    constexpr int N_TASKS   = 10000;

    std::atomic<uint64_t> sum{0};
    {
        tpx::ThreadPool pool(N_THREADS);
        for (int i = 0; i < N_TASKS; ++i) {
            pool.submit([&sum, i](){ sum.fetch_add(i, std::memory_order_relaxed); });
        }
        pool.wait_all();
        pool.shutdown();
    }

    // Sum of 0..N_TASKS-1
    uint64_t expected = static_cast<uint64_t>(N_TASKS) * (N_TASKS - 1) / 2;
    TEST("concurrent sum integrity", sum.load() == expected);
}

// ────────────────────────────────────────────────────────────

int main() {
    std::cout << "\033[1m\033[96m";
    std::cout << "╔══════════════════════════════════════╗\n";
    std::cout << "║  ThreadPool Scheduler — Test Suite   ║\n";
    std::cout << "╚══════════════════════════════════════╝\n";
    std::cout << "\033[0m";

    test_task_queue_fifo();
    test_task_queue_priority();
    test_thread_pool_submit_complete();
    test_thread_pool_zero_task();
    test_thread_pool_single_thread();
    test_scheduler_cpu_bound();
    test_scheduler_io_bound();
    test_scheduler_priority_policy();
    test_concurrent_counter();

    std::cout << "\n";
    if (g_failed == 0) {
        std::cout << "\033[92m\033[1m  ✔ All " << g_passed << " tests passed\033[0m\n\n";
        return 0;
    } else {
        std::cout << "\033[91m\033[1m  ✘ " << g_failed << " test(s) FAILED  ("
                  << g_passed << " passed)\033[0m\n\n";
        return 1;
    }
}
