#pragma once

#include "ffmpeg/ffmpeg_runner.h"
#include "tasks/task.h"
#include "tasks/task_queue.h"

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <vector>

namespace soniclite {

inline constexpr int kMinWorkerCount = 1;
inline constexpr int kDefaultWorkerCount = 2;
inline constexpr int kMaxWorkerCount = 4;

struct DownloadResult {
    bool success = false;
    bool cancelled = false;
    std::filesystem::path local_temp_file;
    std::wstring suggested_stem;
    std::wstring error_message;
};

using AuthorizedDownloadFn = std::function<DownloadResult(
    const std::wstring& url,
    const std::filesystem::path& temp_dir,
    std::atomic<bool>* cancel_flag,
    const std::function<void(double percent)>& on_download_progress)>;

using TaskUpdateCallback = std::function<void(const ProgressUpdate&)>;

// Fixed-size worker pool (1 to 4 threads) pulling from a bounded TaskQueue.
class WorkerPool {
public:
    using TaskExecutor = std::function<void(const std::shared_ptr<ConversionTask>&)>;

    WorkerPool(int worker_count, TaskQueue& queue, TaskExecutor executor);
    ~WorkerPool();

    WorkerPool(const WorkerPool&) = delete;
    WorkerPool& operator=(const WorkerPool&) = delete;

    void Start();
    void StopAndJoin();
    int WorkerCount() const noexcept { return worker_count_; }

private:
    void WorkerLoop();

    int worker_count_ = kDefaultWorkerCount;
    TaskQueue& queue_;
    TaskExecutor executor_;
    std::vector<std::thread> workers_;
    bool started_ = false;
};

// High-level manager owning task registry, bounded queue, worker pool,
// concurrency semaphore for FFmpeg processes, cancellation, retry, and orderly shutdown.
class WorkerManager {
public:
    explicit WorkerManager(int worker_count = kDefaultWorkerCount,
                           int max_concurrent_ffmpeg = kDefaultWorkerCount,
                           std::size_t max_queue_capacity = 256);
    ~WorkerManager();

    WorkerManager(const WorkerManager&) = delete;
    WorkerManager& operator=(const WorkerManager&) = delete;

    void SetUpdateCallback(TaskUpdateCallback callback);
    void SetDownloadHandler(AuthorizedDownloadFn handler);
    void SetDiagnosticsCache(const FfmpegDiagnostics& diagnostics);

    void Start();
    void Shutdown();

    // Update worker count / max concurrent FFmpeg (clamped to 1..4).
    // If already running, safely restarts pool once idle or applies immediately when idle.
    void ConfigureConcurrency(int worker_count, int max_concurrent_ffmpeg);
    int GetWorkerCount() const noexcept { return worker_count_; }
    int GetMaxConcurrentFfmpeg() const noexcept { return max_concurrent_ffmpeg_; }

    // Submit a new conversion task; returns assigned task ID (>0) or 0 if queue is full/shut down.
    std::uint64_t SubmitTask(ConversionTask task);

    // Cancel a queued or active task.
    bool CancelTask(std::uint64_t task_id);

    // Cancel all queued and active tasks.
    void CancelAll();

    // Retry a failed or cancelled task (resets cancel flag & re-enqueues).
    bool RetryTask(std::uint64_t task_id);

    // Remove a non-active (terminal or waiting) task from registry/queue.
    bool RemoveTask(std::uint64_t task_id);

    // Snapshot of task state for UI or history inspection.
    std::optional<ConversionTask> GetTaskSnapshot(std::uint64_t task_id) const;

    bool HasActiveTasks() const;

private:
    void ExecuteTask(const std::shared_ptr<ConversionTask>& task);
    void EmitUpdate(const std::shared_ptr<ConversionTask>& task,
                    double elapsed_sec,
                    const std::wstring& speed_text = {},
                    bool is_final_record = false);
    void AcquireFfmpegSlot();
    void ReleaseFfmpegSlot();

    int worker_count_ = kDefaultWorkerCount;
    int max_concurrent_ffmpeg_ = kDefaultWorkerCount;

    TaskQueue queue_;
    std::unique_ptr<WorkerPool> pool_;

    mutable std::mutex state_mutex_;
    std::unordered_map<std::uint64_t, std::shared_ptr<ConversionTask>> tasks_;
    std::atomic<std::uint64_t> next_task_id_{1};
    std::atomic<bool> shutting_down_{false};

    std::mutex callback_mutex_;
    TaskUpdateCallback update_callback_;
    AuthorizedDownloadFn download_handler_;

    std::mutex diag_mutex_;
    std::optional<FfmpegDiagnostics> cached_diag_;

    // Semaphore limiting concurrent FFmpeg subprocesses
    std::mutex ffmpeg_slot_mutex_;
    std::condition_variable ffmpeg_slot_cv_;
    int active_ffmpeg_count_ = 0;
};

} // namespace soniclite
