#include "tasks/task_queue.h"

#include <algorithm>

namespace soniclite {

TaskQueue::TaskQueue(std::size_t max_capacity)
    : max_capacity_(std::max<std::size_t>(1, max_capacity)) {}

bool TaskQueue::TryEnqueue(std::shared_ptr<ConversionTask> task) {
    if (!task) {
        return false;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (shutdown_ || queue_.size() >= max_capacity_) {
            return false;
        }
        queue_.push_back(std::move(task));
    }
    cv_.notify_one();
    return true;
}

std::shared_ptr<ConversionTask> TaskQueue::PopBlocking() {
    std::unique_lock<std::mutex> lock(mutex_);
    cv_.wait(lock, [this]() { return shutdown_ || !queue_.empty(); });
    if (queue_.empty()) {
        return nullptr;
    }
    auto task = std::move(queue_.front());
    queue_.pop_front();
    return task;
}

bool TaskQueue::RemovePending(std::uint64_t task_id) {
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find_if(queue_.begin(), queue_.end(), [task_id](const auto& t) {
        return t && t->id == task_id;
    });
    if (it == queue_.end()) {
        return false;
    }
    queue_.erase(it);
    return true;
}

void TaskQueue::CancelAllPending() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& task : queue_) {
        if (task && task->cancel_flag) {
            task->cancel_flag->store(true, std::memory_order_relaxed);
        }
    }
    queue_.clear();
}

void TaskQueue::Shutdown() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        shutdown_ = true;
    }
    cv_.notify_all();
}

void TaskQueue::Reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
    shutdown_ = false;
}

std::size_t TaskQueue::Size() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

bool TaskQueue::IsShutdown() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return shutdown_;
}

} // namespace soniclite
