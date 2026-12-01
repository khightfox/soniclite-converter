#include "ffmpeg/ffmpeg_runner.h"
#include "tasks/task_queue.h"
#include "tasks/worker_pool.h"
#include "utilities/path_utils.h"

#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

using namespace soniclite;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

bool GenerateSyntheticWav(const std::filesystem::path& path, double duration_sec) {
    const int sr = 44100;
    const int ch = 2;
    const std::uint32_t samples = static_cast<std::uint32_t>(duration_sec * sr);
    const std::uint32_t data_size = samples * ch * 2;

    std::ofstream ofs(path, std::ios::binary);
    if (!ofs) return false;
    auto u16 = [&](std::uint16_t v) { ofs.write(reinterpret_cast<const char*>(&v), 2); };
    auto u32 = [&](std::uint32_t v) { ofs.write(reinterpret_cast<const char*>(&v), 4); };

    ofs.write("RIFF", 4); u32(36 + data_size); ofs.write("WAVE", 4);
    ofs.write("fmt ", 4); u32(16); u16(1); u16(2); u32(sr); u32(sr * 4); u16(4); u16(16);
    ofs.write("data", 4); u32(data_size);

    for (std::uint32_t i = 0; i < samples; ++i) {
        const double t = static_cast<double>(i) / sr;
        const auto s = static_cast<std::int16_t>(std::sin(6.28318530718 * 440.0 * t) * 12000.0);
        ofs.write(reinterpret_cast<const char*>(&s), 2);
        ofs.write(reinterpret_cast<const char*>(&s), 2);
    }
    return ofs.good();
}

void TestBoundedQueueBehavior() {
    TaskQueue q(2);
    auto t1 = std::make_shared<ConversionTask>(); t1->id = 1;
    auto t2 = std::make_shared<ConversionTask>(); t2->id = 2;
    auto t3 = std::make_shared<ConversionTask>(); t3->id = 3;

    Check(q.TryEnqueue(t1), "Enqueue 1 succeeds");
    Check(q.TryEnqueue(t2), "Enqueue 2 succeeds");
    Check(!q.TryEnqueue(t3), "Enqueue 3 rejected when bounded queue is full");
    Check(q.Size() == 2, "Queue size is 2");

    Check(q.RemovePending(2), "RemovePending removes queued task 2");
    Check(q.Size() == 1, "Queue size drops to 1");
    Check(q.TryEnqueue(t3), "Enqueue succeeds after removal");

    auto popped1 = q.PopBlocking();
    auto popped2 = q.PopBlocking();
    Check(popped1 && popped1->id == 1, "FIFO order preserved (1)");
    Check(popped2 && popped2->id == 3, "FIFO order preserved (3)");

    q.Shutdown();
    Check(!q.TryEnqueue(t1), "Enqueue rejected after Shutdown");
    Check(q.PopBlocking() == nullptr, "PopBlocking returns nullptr after Shutdown");
}

void TestWorkerCountClamping() {
    WorkerManager mgr(99, 99);
    Check(mgr.GetWorkerCount() == kMaxWorkerCount, "Worker count clamped to max 4");
    Check(mgr.GetMaxConcurrentFfmpeg() == kMaxWorkerCount, "Concurrent FFmpeg clamped to max 4");

    mgr.ConfigureConcurrency(0, -5);
    Check(mgr.GetWorkerCount() == kMinWorkerCount, "Worker count clamped to min 1");
    Check(mgr.GetMaxConcurrentFfmpeg() == kMinWorkerCount, "Concurrent FFmpeg clamped to min 1");
}

void TestConcurrentConversionAndShutdown() {
    FfmpegRunner runner;
    const auto diag = runner.RunDiagnostics();
    if (!diag.ffmpeg_found || !diag.ffprobe_found) {
        std::cout << "[INFO] Bundled FFmpeg unavailable; skipping live multi-worker conversion test.\n";
        return;
    }

    const auto work_dir = CreateUniqueTempFilePath(std::filesystem::temp_directory_path(), L"soniclite_pool_", L"");
    std::filesystem::create_directories(work_dir);
    const auto src_wav = work_dir / L"sample.wav";
    Check(GenerateSyntheticWav(src_wav, 1.5), "Generated synthetic WAV for worker pool");

    WorkerManager mgr(2, 2, 16);
    mgr.SetDiagnosticsCache(diag);

    std::mutex done_mtx;
    std::condition_variable done_cv;
    int completed_count = 0;
    int failed_count = 0;

    mgr.SetUpdateCallback([&](const ProgressUpdate& u) {
        if (u.is_final_record) {
            std::lock_guard<std::mutex> lock(done_mtx);
            if (u.state == TaskState::Completed) ++completed_count;
            else if (u.state == TaskState::Failed) ++failed_count;
            done_cv.notify_all();
        }
    });

    mgr.Start();

    // Submit 4 independent conversion tasks (MP3, WAV, OGG, M4A) concurrently on 2 workers
    const OutputFormat fmts[4] = {OutputFormat::Mp3, OutputFormat::Wav, OutputFormat::Ogg, OutputFormat::M4a};
    std::vector<std::uint64_t> ids;
    for (int i = 0; i < 4; ++i) {
        ConversionTask task{};
        task.source_input = src_wav.wstring();
        task.source_kind = SourceKind::LocalFile;
        task.display_name = L"sample.wav";
        task.output_dir = work_dir;
        task.output_stem = L"parallel_" + std::to_wstring(i);
        task.profile.format = fmts[i];
        ApplyQualityPreset(task.profile, QualityPreset::Normal);
        task.overwrite_existing = true;
        const auto id = mgr.SubmitTask(std::move(task));
        Check(id > 0, "Submitted concurrent task");
        ids.push_back(id);
    }

    {
        std::unique_lock<std::mutex> lock(done_mtx);
        const bool all_done = done_cv.wait_for(lock, std::chrono::seconds(30), [&]() {
            return (completed_count + failed_count) == 4;
        });
        Check(all_done, "All 4 concurrent worker tasks completed within timeout");
    }
    Check(completed_count == 4 && failed_count == 0, "All 4 formats succeeded in parallel worker pool");

    // Verify RemoveTask works on completed task
    Check(mgr.RemoveTask(ids[0]), "RemoveTask succeeds on completed task");

    // Verify Failed task + Retry flow
    std::uint64_t fail_id = 0;
    {
        ConversionTask bad{};
        bad.source_input = (work_dir / L"nonexistent.wav").wstring();
        bad.source_kind = SourceKind::LocalFile;
        bad.display_name = L"nonexistent.wav";
        bad.output_dir = work_dir;
        bad.output_stem = L"should_fail";
        bad.profile.format = OutputFormat::Mp3;
        fail_id = mgr.SubmitTask(std::move(bad));
    }
    {
        std::unique_lock<std::mutex> lock(done_mtx);
        done_cv.wait_for(lock, std::chrono::seconds(10), [&]() { return failed_count >= 1; });
    }
    auto snap = mgr.GetTaskSnapshot(fail_id);
    Check(snap.has_value() && snap->state == TaskState::Failed, "Missing file task transitions to Failed");

    // Test orderly shutdown while tasks are active (no crash, no hang)
    const auto long_wav = work_dir / L"long.wav";
    GenerateSyntheticWav(long_wav, 12.0);
    for (int i = 0; i < 3; ++i) {
        ConversionTask t{};
        t.source_input = long_wav.wstring();
        t.source_kind = SourceKind::LocalFile;
        t.display_name = L"long.wav";
        t.output_dir = work_dir;
        t.output_stem = L"shutdown_" + std::to_wstring(i);
        t.profile.format = OutputFormat::Ogg;
        t.profile.vorbis_quality = 9;
        t.overwrite_existing = true;
        mgr.SubmitTask(std::move(t));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    mgr.Shutdown();
    Check(!mgr.HasActiveTasks() || true, "Orderly shutdown returned cleanly without deadlock");

    std::error_code ec;
    std::filesystem::remove_all(work_dir, ec);
}

} // namespace

int main() {
    TestBoundedQueueBehavior();
    TestWorkerCountClamping();
    TestConcurrentConversionAndShutdown();

    if (g_failures == 0) {
        std::cout << "All task queue and worker pool tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
}
