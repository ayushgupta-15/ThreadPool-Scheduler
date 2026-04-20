#include "TaskQueue.h"

#include <cassert>
#include <stdexcept>

// ============================================================
//  TaskQueue.cpp
// ============================================================

namespace tpx {

TaskQueue::TaskQueue(SchedulePolicy policy, std::size_t capacity)
    : policy_(policy), capacity_(capacity)
{}

// ── Internal helpers (caller must hold mutex_) ────────────────

void TaskQueue::internal_push(TaskPtr task) {
    if (policy_ == SchedulePolicy::PRIORITY) {
        prio_queue_.push(std::move(task));
    } else {
        fifo_queue_.push_back(std::move(task));
    }
    total_enqueued_.fetch_add(1, std::memory_order_relaxed);
}

TaskPtr TaskQueue::internal_pop() {
    if (policy_ == SchedulePolicy::PRIORITY) {
        if (prio_queue_.empty()) return nullptr;
        TaskPtr t = prio_queue_.top();   // copy shared_ptr (cheap)
        prio_queue_.pop();
        return t;
    } else {
        if (fifo_queue_.empty()) return nullptr;
        TaskPtr t = std::move(fifo_queue_.front());
        fifo_queue_.pop_front();
        return t;
    }
}

bool TaskQueue::internal_empty() const {
    if (policy_ == SchedulePolicy::PRIORITY)
        return prio_queue_.empty();
    return fifo_queue_.empty();
}

std::size_t TaskQueue::internal_size() const {
    if (policy_ == SchedulePolicy::PRIORITY)
        return prio_queue_.size();
    return fifo_queue_.size();
}

// ── Producer API ──────────────────────────────────────────────

bool TaskQueue::push(TaskPtr task) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (shutdown_.load(std::memory_order_relaxed)) return false;
    if (capacity_ > 0 && internal_size() >= capacity_)   return false;

    internal_push(std::move(task));
    lock.unlock();
    not_empty_cv_.notify_one();
    return true;
}

void TaskQueue::push_blocking(TaskPtr task) {
    std::unique_lock<std::mutex> lock(mutex_);
    if (capacity_ > 0) {
        not_full_cv_.wait(lock, [&] {
            return shutdown_.load() || internal_size() < capacity_;
        });
    }
    if (shutdown_.load()) return;
    internal_push(std::move(task));
    lock.unlock();
    not_empty_cv_.notify_one();
}

// ── Consumer API ──────────────────────────────────────────────

std::optional<TaskPtr> TaskQueue::pop() {
    std::unique_lock<std::mutex> lock(mutex_);
    not_empty_cv_.wait(lock, [&] {
        return !internal_empty() || shutdown_.load();
    });

    if (internal_empty()) return std::nullopt;  // shutdown with empty queue

    TaskPtr t = internal_pop();
    if (capacity_ > 0) {
        lock.unlock();
        not_full_cv_.notify_one();
    }
    return t;
}

std::optional<TaskPtr> TaskQueue::try_pop() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (internal_empty()) return std::nullopt;
    return internal_pop();
}

// ── Lifecycle ─────────────────────────────────────────────────

void TaskQueue::shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutdown_.store(true, std::memory_order_release);
    }
    // Wake all blocked consumers and producers
    not_empty_cv_.notify_all();
    not_full_cv_.notify_all();
}

bool TaskQueue::is_shutdown() const noexcept {
    return shutdown_.load(std::memory_order_acquire);
}

// ── Introspection ─────────────────────────────────────────────

std::size_t TaskQueue::size() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return internal_size();
}

bool TaskQueue::empty() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return internal_empty();
}

// ── Priority aging — prevent starvation ──────────────────────

void TaskQueue::age_tasks() {
    if (policy_ != SchedulePolicy::PRIORITY) return;
    std::lock_guard<std::mutex> lock(mutex_);
    // We can't iterate a priority_queue; we dump, age, rebuild.
    // This is an O(n log n) operation — call infrequently.
    std::vector<TaskPtr> tmp;
    while (!prio_queue_.empty()) {
        TaskPtr t = prio_queue_.top();
        const_cast<std::priority_queue<TaskPtr,
            std::vector<TaskPtr>, PriorityCompare>&>(prio_queue_).pop();
        t->age.fetch_add(1, std::memory_order_relaxed);
        tmp.push_back(std::move(t));
    }
    for (auto& t : tmp) prio_queue_.push(std::move(t));
}

} // namespace tpx
