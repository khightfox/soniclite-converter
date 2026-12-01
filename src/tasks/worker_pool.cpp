#include "tasks/worker_pool.h"

#include "app/app_config.h"
#include "utilities/path_utils.h"

#include <algorithm>
#include <chrono>
#include <system_error>

namespace soniclite {

namespace {

std::int64_t CurrentUnixEpochSeconds() {
    const auto now = std::chrono::system_clock::now();
    return std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count();
}

int ClampWorkerCount(int count) noexcept {
    return std::clamp(count, kMinWorkerCount, kMaxWorkerCount);
}

} // namespace

// ---------------------- WorkerPool ----------------------

WorkerPool::WorkerPool(int worker_count, TaskQueue& queue, TaskExecutor executor)
    : worker_count_(ClampWorkerCount(worker_count)),
      queue_(queue),
      executor_(std::move(executor)) {}

WorkerPool::~WorkerPool() {
    StopAndJoin();
}

void WorkerPool::Start() {
    if (started_) {
        return;
    }
    started_ = true;
    workers_.reserve(static_cast<size_t>(worker_count_));
    for (int i = 0; i < worker_count_; ++i) {
        workers_.emplace_back(&WorkerPool::WorkerLoop, this);
    }
}

void WorkerPool::StopAndJoin() {
    if (!started_) {
        return;
    }
    queue_.Shutdown();
    for (auto& t : workers_) {
        if (t.joinable()) {
            t.join();
        }
    }
    workers_.clear();
    started_ = false;
}

void WorkerPool::WorkerLoop() {
    for (;;) {
        auto task = queue_.PopBlocking();
        if (!task) {
            break;
        }
        if (executor_) {
            executor_(task);
        }
    }
}

// ---------------------- WorkerManager ----------------------

WorkerManager::WorkerManager(int worker_count, int max_concurrent_ffmpeg, std::size_t max_queue_capacity)
    : worker_count_(ClampWorkerCount(worker_count)),
      max_concurrent_ffmpeg_(ClampWorkerCount(max_concurrent_ffmpeg)),
      queue_(max_queue_capacity) {}

WorkerManager::~WorkerManager() {
    Shutdown();
}

void WorkerManager::SetUpdateCallback(TaskUpdateCallback callback) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    update_callback_ = std::move(callback);
}

void WorkerManager::SetDownloadHandler(AuthorizedDownloadFn handler) {
    std::lock_guard<std::mutex> lock(callback_mutex_);
    download_handler_ = std::move(handler);
}

void WorkerManager::SetDiagnosticsCache(const FfmpegDiagnostics& diagnostics) {
    std::lock_guard<std::mutex> lock(diag_mutex_);
    cached_diag_ = diagnostics;
}

void WorkerManager::Start() {
    shutting_down_.store(false, std::memory_order_relaxed);
    queue_.Reset();
    if (!pool_) {
        pool_ = std::make_unique<WorkerPool>(
            worker_count_,
            queue_,
            [this](const std::shared_ptr<ConversionTask>& task) { ExecuteTask(task); });
        pool_->Start();
    }
}

void WorkerManager::Shutdown() {
    shutting_down_.store(true, std::memory_order_relaxed);
    CancelAll();
    if (pool_) {
        pool_->StopAndJoin();
        pool_.reset();
    }
}

void WorkerManager::ConfigureConcurrency(int worker_count, int max_concurrent_ffmpeg) {
    const int clamped_workers = ClampWorkerCount(worker_count);
    const int clamped_ffmpeg = ClampWorkerCount(max_concurrent_ffmpeg);
    {
        std::lock_guard<std::mutex> lock(ffmpeg_slot_mutex_);
        max_concurrent_ffmpeg_ = clamped_ffmpeg;
    }
    ffmpeg_slot_cv_.notify_all();

    if (clamped_workers == worker_count_) {
        return;
    }

    worker_count_ = clamped_workers;
    if (pool_ && !HasActiveTasks()) {
        pool_->StopAndJoin();
        pool_.reset();
        Start();
    }
}

std::uint64_t WorkerManager::SubmitTask(ConversionTask task) {
    if (shutting_down_.load(std::memory_order_relaxed)) {
        return 0;
    }
    if (!pool_) {
        Start();
    }

    auto shared = std::make_shared<ConversionTask>(std::move(task));
    shared->id = next_task_id_.fetch_add(1, std::memory_order_relaxed);
    shared->state = TaskState::Waiting;
    shared->progress_percent = 0.0;
    shared->created_epoch_sec = CurrentUnixEpochSeconds();
    shared->cancel_flag = std::make_shared<std::atomic<bool>>(false);

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        tasks_[shared->id] = shared;
    }

    if (!queue_.TryEnqueue(shared)) {
        std::lock_guard<std::mutex> lock(state_mutex_);
        tasks_.erase(shared->id);
        return 0;
    }

    EmitUpdate(shared, 0.0);
    return shared->id;
}

bool WorkerManager::CancelTask(std::uint64_t task_id) {
    std::shared_ptr<ConversionTask> task;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        const auto it = tasks_.find(task_id);
        if (it == tasks_.end()) {
            return false;
        }
        task = it->second;
        if (IsTerminalTaskState(task->state)) {
            return false;
        }
        task->cancel_flag->store(true, std::memory_order_relaxed);
    }

    // If still waiting in the queue (not yet picked up by a worker), finalize cancellation immediately
    if (queue_.RemovePending(task_id)) {
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            task->state = TaskState::Cancelled;
            task->error_message = L"Task cancelled.";
            task->completed_epoch_sec = CurrentUnixEpochSeconds();
        }
        EmitUpdate(task, 0.0, {}, true);
    }
    return true;
}

void WorkerManager::CancelAll() {
    queue_.CancelAllPending();
    std::vector<std::shared_ptr<ConversionTask>> active;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        for (auto& [id, task] : tasks_) {
            if (task && !IsTerminalTaskState(task->state)) {
                task->cancel_flag->store(true, std::memory_order_relaxed);
                if (task->state == TaskState::Waiting) {
                    task->state = TaskState::Cancelled;
                    task->error_message = L"Task cancelled.";
                    task->completed_epoch_sec = CurrentUnixEpochSeconds();
                    active.push_back(task);
                }
            }
        }
    }
    for (const auto& t : active) {
        EmitUpdate(t, 0.0, {}, true);
    }
}

bool WorkerManager::RetryTask(std::uint64_t task_id) {
    if (shutting_down_.load(std::memory_order_relaxed)) {
        return false;
    }
    std::shared_ptr<ConversionTask> task;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        const auto it = tasks_.find(task_id);
        if (it == tasks_.end()) {
            return false;
        }
        task = it->second;
        if (task->state != TaskState::Failed && task->state != TaskState::Cancelled) {
            return false;
        }
        task->state = TaskState::Waiting;
        task->progress_percent = 0.0;
        task->error_message.clear();
        task->technical_details.clear();
        task->completed_epoch_sec = 0;
        task->cancel_flag = std::make_shared<std::atomic<bool>>(false);
    }

    if (!queue_.TryEnqueue(task)) {
        return false;
    }
    EmitUpdate(task, 0.0);
    return true;
}

bool WorkerManager::RemoveTask(std::uint64_t task_id) {
    std::shared_ptr<ConversionTask> task;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        const auto it = tasks_.find(task_id);
        if (it == tasks_.end()) {
            return false;
        }
        task = it->second;
        if (!IsTerminalTaskState(task->state) && task->state != TaskState::Waiting) {
            return false;
        }
    }
    if (task->state == TaskState::Waiting) {
        queue_.RemovePending(task_id);
    }
    std::lock_guard<std::mutex> lock(state_mutex_);
    tasks_.erase(task_id);
    return true;
}

std::optional<ConversionTask> WorkerManager::GetTaskSnapshot(std::uint64_t task_id) const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    const auto it = tasks_.find(task_id);
    if (it == tasks_.end() || !it->second) {
        return std::nullopt;
    }
    return *it->second;
}

bool WorkerManager::HasActiveTasks() const {
    std::lock_guard<std::mutex> lock(state_mutex_);
    for (const auto& [id, task] : tasks_) {
        if (task && !IsTerminalTaskState(task->state)) {
            return true;
        }
    }
    return false;
}

void WorkerManager::AcquireFfmpegSlot() {
    std::unique_lock<std::mutex> lock(ffmpeg_slot_mutex_);
    ffmpeg_slot_cv_.wait(lock, [this]() {
        return active_ffmpeg_count_ < max_concurrent_ffmpeg_ ||
               shutting_down_.load(std::memory_order_relaxed);
    });
    ++active_ffmpeg_count_;
}

void WorkerManager::ReleaseFfmpegSlot() {
    {
        std::lock_guard<std::mutex> lock(ffmpeg_slot_mutex_);
        if (active_ffmpeg_count_ > 0) {
            --active_ffmpeg_count_;
        }
    }
    ffmpeg_slot_cv_.notify_one();
}

void WorkerManager::EmitUpdate(const std::shared_ptr<ConversionTask>& task,
                               double elapsed_sec,
                               const std::wstring& speed_text,
                               bool is_final_record) {
    ProgressUpdate update{};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        update.task_id = task->id;
        update.state = task->state;
        update.progress_percent = task->progress_percent;
        update.elapsed_seconds = elapsed_sec;
        update.display_name = task->display_name;
        update.profile_summary = DescribeConversionProfile(task->profile);
        update.output_path = task->output_path.wstring();
        update.speed_text = speed_text;
        update.error_message = task->error_message;
        update.technical_details = task->technical_details;
        update.output_size_bytes = task->output_size_bytes;
        update.duration_seconds = task->duration_seconds;
        update.is_final_record = is_final_record;
    }

    TaskUpdateCallback cb;
    {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        cb = update_callback_;
    }
    if (cb) {
        cb(update);
    }
}

void WorkerManager::ExecuteTask(const std::shared_ptr<ConversionTask>& task) {
    const auto start_tp = std::chrono::steady_clock::now();
    auto elapsed_now = [&]() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start_tp).count();
    };

    if (task->cancel_flag->load(std::memory_order_relaxed) || shutting_down_.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            task->state = TaskState::Cancelled;
            task->error_message = L"Task cancelled.";
            task->completed_epoch_sec = CurrentUnixEpochSeconds();
        }
        EmitUpdate(task, elapsed_now(), {}, true);
        return;
    }

    // Stage 1: Validating
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        task->state = TaskState::Validating;
        task->progress_percent = 0.0;
    }
    EmitUpdate(task, elapsed_now());

    std::filesystem::path local_input_path;
    std::filesystem::path downloaded_temp_file;

    // Copy immutable task parameters outside locks
    SourceKind src_kind = SourceKind::LocalFile;
    std::wstring src_input;
    std::filesystem::path temp_dir;
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        src_kind = task->source_kind;
        src_input = task->source_input;
        temp_dir = task->temp_dir.empty() ? GetTempWorkDirectory() : task->temp_dir;
    }

    // Stage 2: Authorized URL download (if applicable)
    if (src_kind == SourceKind::AuthorizedDirectUrl) {
        AuthorizedDownloadFn downloader;
        {
            std::lock_guard<std::mutex> lock(callback_mutex_);
            downloader = download_handler_;
        }
        if (!downloader) {
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                task->state = TaskState::Failed;
                task->error_message = L"URL download handler is not configured.";
                task->completed_epoch_sec = CurrentUnixEpochSeconds();
            }
            EmitUpdate(task, elapsed_now(), {}, true);
            return;
        }

        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            task->state = TaskState::Downloading;
            task->progress_percent = 0.0;
        }
        EmitUpdate(task, elapsed_now());

        const auto dl_res = downloader(
            src_input,
            temp_dir,
            task->cancel_flag.get(),
            [&](double dl_pct) {
                {
                    std::lock_guard<std::mutex> lock(state_mutex_);
                    // Allocate 0..40% of overall progress to download phase
                    task->progress_percent = std::clamp(dl_pct, 0.0, 100.0) * 0.40;
                }
                EmitUpdate(task, elapsed_now());
            });

        if (dl_res.cancelled || task->cancel_flag->load(std::memory_order_relaxed)) {
            if (!dl_res.local_temp_file.empty()) {
                std::error_code ec;
                std::filesystem::remove(dl_res.local_temp_file, ec);
            }
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                task->state = TaskState::Cancelled;
                task->error_message = L"Task cancelled.";
                task->completed_epoch_sec = CurrentUnixEpochSeconds();
            }
            EmitUpdate(task, elapsed_now(), {}, true);
            return;
        }

        if (!dl_res.success || dl_res.local_temp_file.empty()) {
            if (!dl_res.local_temp_file.empty()) {
                std::error_code ec;
                std::filesystem::remove(dl_res.local_temp_file, ec);
            }
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                task->state = TaskState::Failed;
                task->error_message = dl_res.error_message.empty() ? L"Download failed." : dl_res.error_message;
                task->completed_epoch_sec = CurrentUnixEpochSeconds();
            }
            EmitUpdate(task, elapsed_now(), {}, true);
            return;
        }

        downloaded_temp_file = dl_res.local_temp_file;
        local_input_path = downloaded_temp_file;
        if (!dl_res.suggested_stem.empty()) {
            std::lock_guard<std::mutex> lock(state_mutex_);
            if (task->output_stem.empty()) {
                task->output_stem = dl_res.suggested_stem;
            }
        }
    } else {
        local_input_path = std::filesystem::path(src_input);
    }

    // Stage 3: Converting (bounded by max_concurrent_ffmpeg_)
    AcquireFfmpegSlot();
    struct SlotGuard {
        WorkerManager* self;
        ~SlotGuard() { self->ReleaseFfmpegSlot(); }
    } slot_guard{this};

    struct TempCleanupGuard {
        std::filesystem::path path;
        ~TempCleanupGuard() {
            if (!path.empty()) {
                std::error_code ec;
                std::filesystem::remove(path, ec);
            }
        }
    } dl_cleanup{downloaded_temp_file};

    if (task->cancel_flag->load(std::memory_order_relaxed) || shutting_down_.load(std::memory_order_relaxed)) {
        {
            std::lock_guard<std::mutex> lock(state_mutex_);
            task->state = TaskState::Cancelled;
            task->error_message = L"Task cancelled.";
            task->completed_epoch_sec = CurrentUnixEpochSeconds();
        }
        EmitUpdate(task, elapsed_now(), {}, true);
        return;
    }

    ConversionOptions opts{};
    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        task->state = TaskState::Converting;
        opts.input_file = local_input_path;
        opts.output_dir = task->output_dir;
        opts.output_stem = task->output_stem;
        opts.profile = task->profile;
        opts.overwrite_existing = task->overwrite_existing;
        opts.auto_rename_if_exists = task->auto_rename_if_exists;
        opts.temp_dir = task->temp_dir;
        opts.custom_ffmpeg_dir = task->custom_ffmpeg_dir;
    }
    EmitUpdate(task, elapsed_now());

    std::optional<FfmpegDiagnostics> diag_copy;
    {
        std::lock_guard<std::mutex> lock(diag_mutex_);
        diag_copy = cached_diag_;
    }

    const double base_pct = (src_kind == SourceKind::AuthorizedDirectUrl) ? 40.0 : 0.0;
    const double pct_scale = (src_kind == SourceKind::AuthorizedDirectUrl) ? 0.60 : 1.0;

    const auto conv_res = ConvertLocalFile(
        opts,
        task->cancel_flag.get(),
        [&](const FfmpegProgress& prog) {
            {
                std::lock_guard<std::mutex> lock(state_mutex_);
                task->progress_percent = std::clamp(base_pct + prog.percent * pct_scale, 0.0, 100.0);
            }
            EmitUpdate(task, elapsed_now(), prog.speed_text);
        },
        diag_copy.has_value() ? &(*diag_copy) : nullptr);

    {
        std::lock_guard<std::mutex> lock(state_mutex_);
        task->duration_seconds = conv_res.input_info.duration_seconds;
        task->technical_details = conv_res.technical_details;
        task->completed_epoch_sec = CurrentUnixEpochSeconds();

        if (conv_res.cancelled) {
            task->state = TaskState::Cancelled;
            task->error_message = L"Task cancelled.";
        } else if (conv_res.success) {
            task->state = TaskState::Completed;
            task->progress_percent = 100.0;
            task->output_path = conv_res.final_output_path;
            task->output_size_bytes = conv_res.output_size_bytes;
            task->error_message.clear();
        } else {
            task->state = TaskState::Failed;
            task->error_message = conv_res.error_message.empty() ? L"Conversion failed." : conv_res.error_message;
        }
    }

    EmitUpdate(task, elapsed_now(), {}, true);
}

} // namespace soniclite
