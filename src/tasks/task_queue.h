#pragma once

#include "tasks/task.h"

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>

namespace soniclite {

// Bounded, thread-safe FIFO queue for conversion tasks.
class TaskQueue {
public:
    explicit TaskQueue(std::size_t max_capacity = 256);
    ~TaskQueue() = default;

    TaskQueue(const TaskQueue&) = delete;
    TaskQueue& operator=(const TaskQueue&) = delete;

    // Non-blocking bounded enqueue; returns false if full or shut down.
    bool TryEnqueue(std::shared_ptr<ConversionTask> task);

    // Blocks until a task is available or shutdown is requested.
    // Returns nullptr when shut down and drained.
    std::shared_ptr<ConversionTask> PopBlocking();

    // Remove a waiting task by ID (returns true if removed before a worker picked it up).
    bool RemovePending(std::uint64_t task_id);

    // Clear all pending (not yet started) tasks and mark them cancelled.
    void CancelAllPending();

    // Wake all waiting threads and reject further enqueues.
    void Shutdown();

    // Re-open queue after shutdown (for controlled resets).
    void Reset();

    std::size_t Size() const;
    std::size_t Capacity() const noexcept { return max_capacity_; }
    bool IsShutdown() const;

private:
    const std::size_t max_capacity_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<std::shared_ptr<ConversionTask>> queue_;
    bool shutdown_ = false;
};

} // namespace soniclite
