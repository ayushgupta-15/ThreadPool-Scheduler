#include "ThreadPool.h"
#include "Terminal.h"

#include <cassert>
#include <iostream>
#include <algorithm>
#include <numeric>

// ============================================================
//  ThreadPool.cpp
// ============================================================

namespace tpx {

// ── Static member initialisation ──────────────────────────────
std::atomic<TaskID> ThreadPool::task_id_counter_{1};

// ────────────────────────────────────────────────────────────
//  Worker
// ────────────────────────────────────────────────────────────

Worker::Worker(uint32_t id, TaskQueue& queue, std::atomic<bool>& pool_running)
    : id_(id), queue_(queue), pool_running_(pool_running)
{
    stats_.worker_id = id;
}

void Worker::start() {
    thread_ = std::thread(&Worker::run, this);
}

void Worker::join() {
    if (thread_.joinable()) thread_.join();
}

void Worker::run() {
    while (true) {
        auto idle_start = std::chrono::steady_clock::now();
        idle_.store(true, std::memory_order_release);

        auto opt = queue_.pop();   // blocks until task or shutdown

        auto idle_end = std::chrono::steady_clock::now();
        stats_.idle_us.fetch_add(
            std::chrono::duration_cast<std::chrono::microseconds>(idle_end - idle_start).count(),
            std::memory_order_relaxed
        );

        if (!opt.has_value()) break;  // queue shutdown, no more tasks

        TaskPtr task = std::move(*opt);
        idle_.store(false, std::memory_order_release);

        task->state      = TaskState::RUNNING;
        task->start_time = std::chrono::steady_clock::now();

        // ── Execute with retry ───────────────────────────────
        bool success = false;
        for (int attempt = 0; attempt <= task->max_retries; ++attempt) {
            try {
                task->fn();
                success = true;
                break;
            } catch (const std::exception& ex) {
                task->state = TaskState::RETRYING;
                task->retry_count++;
                if (attempt == task->max_retries) {
                    task->state = TaskState::FAILED;
                    stats_.tasks_failed.fetch_add(1, std::memory_order_relaxed);
                }
            } catch (...) {
                task->state = TaskState::FAILED;
                stats_.tasks_failed.fetch_add(1, std::memory_order_relaxed);
                break;
            }
        }

        task->end_time = std::chrono::steady_clock::now();
        if (success) task->state = TaskState::COMPLETED;

        uint64_t exec_us = std::chrono::duration_cast<std::chrono::microseconds>(
            task->end_time - task->start_time).count();

        stats_.tasks_executed.fetch_add(1, std::memory_order_relaxed);
        stats_.total_exec_us.fetch_add(exec_us, std::memory_order_relaxed);
    }
}

// ────────────────────────────────────────────────────────────
//  ThreadPool
// ────────────────────────────────────────────────────────────

ThreadPool::ThreadPool(uint32_t num_threads, SchedulePolicy policy, std::size_t capacity)
    : queue_(policy, capacity)
{
    running_.store(true, std::memory_order_seq_cst);
    workers_.reserve(num_threads);
    for (uint32_t i = 0; i < num_threads; ++i) {
        workers_.emplace_back(std::make_unique<Worker>(i, queue_, running_));
    }
    for (auto& w : workers_) w->start();
}

ThreadPool::~ThreadPool() {
    if (running_.load()) shutdown();
}

TaskID ThreadPool::submit(std::function<void()> fn, TaskType type, Priority priority) {
    if (!running_.load(std::memory_order_seq_cst)) {
        throw std::runtime_error("ThreadPool: submit() called after shutdown");
    }

    auto task        = std::make_shared<Task>();
    task->id         = task_id_counter_.fetch_add(1, std::memory_order_relaxed);
    task->fn         = std::move(fn);
    task->type       = type;
    task->priority   = priority;
    task->state      = TaskState::PENDING;
    task->submit_time = Clock::now();

    TaskID id = task->id;           // save before move
    queue_.push_blocking(std::move(task));
    return id;
}

void ThreadPool::shutdown() {
    running_.store(false, std::memory_order_release);
    queue_.shutdown();
    for (auto& w : workers_) w->join();
}

void ThreadPool::shutdown_now() {
    running_.store(false, std::memory_order_release);
    queue_.shutdown();
    for (auto& w : workers_) w->join();
}

void ThreadPool::wait_all() {
    // Spin with exponential backoff until queue is drained and all workers idle
    uint64_t backoff_us = 100;
    while (true) {
        bool all_idle = std::all_of(workers_.begin(), workers_.end(),
                                    [](const auto& w){ return w->is_idle(); });
        if (queue_.empty() && all_idle) break;

        std::this_thread::sleep_for(std::chrono::microseconds(backoff_us));
        backoff_us = std::min(backoff_us * 2, static_cast<uint64_t>(5000));
    }
}

std::vector<const WorkerStats*> ThreadPool::worker_stats() const {
    std::vector<const WorkerStats*> out;
    out.reserve(workers_.size());
    for (const auto& w : workers_) out.push_back(&w->stats());
    return out;
}

double ThreadPool::utilization() const {
    if (workers_.empty()) return 0.0;
    uint64_t busy = 0;
    for (const auto& w : workers_) if (!w->is_idle()) ++busy;
    return static_cast<double>(busy) / static_cast<double>(workers_.size());
}

} // namespace tpx
