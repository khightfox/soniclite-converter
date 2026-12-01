#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace soniclite {

struct ProcessResult {
    bool launched = false;
    bool cancelled = false;
    bool timed_out = false;
    std::uint32_t exit_code = 0xFFFFFFFFu;
    std::string stdout_output;
    std::string stderr_output;
    std::wstring launch_error;
};

struct FfmpegProgress {
    double processed_seconds = 0.0;
    double percent = 0.0;
    std::wstring speed_text;
    bool finished = false;
};

struct FfmpegDiagnostics {
    bool ffmpeg_found = false;
    bool ffprobe_found = false;
    std::filesystem::path ffmpeg_path;
    std::filesystem::path ffprobe_path;
    std::wstring version_line;
    std::wstring license_summary;
    std::set<std::wstring> available_encoders;
    std::wstring error_message;

    bool HasEncoder(std::wstring_view encoder_name) const {
        return available_encoders.find(std::wstring(encoder_name)) != available_encoders.end();
    }
};

// Properly quote a single Windows command-line argument compatible with CommandLineToArgvW.
// Never uses cmd.exe or shell interpolation.
std::wstring QuoteWindowsArgument(std::wstring_view arg);
std::wstring BuildWindowsCommandLine(const std::filesystem::path& executable,
                                     const std::vector<std::wstring>& args);

class FfmpegRunner {
public:
    // Optional explicit bin directory override (defaults to bundled paths relative to SonicLite.exe)
    explicit FfmpegRunner(std::filesystem::path custom_ffmpeg_dir = {});

    // Locate bundled ffmpeg.exe / ffprobe.exe relative to executable directory
    std::filesystem::path ResolveFfmpegPath() const;
    std::filesystem::path ResolveFfprobePath() const;

    // Query FFmpeg version, license line, and available audio encoders
    FfmpegDiagnostics RunDiagnostics() const;

    // Run any executable safely without shell, capturing stdout/stderr concurrently without deadlock.
    // Child process is attached to a Windows Job Object with KILL_ON_JOB_CLOSE to prevent orphans.
    static ProcessResult RunProcessSafe(
        const std::filesystem::path& executable,
        const std::vector<std::wstring>& args,
        std::atomic<bool>* cancel_flag = nullptr,
        std::uint32_t timeout_ms = 0,
        const std::function<void(std::string_view)>& on_stdout_line = nullptr);

    // Run FFmpeg with structured args and parse machine-readable -progress pipe:1 updates
    ProcessResult RunConversion(
        const std::vector<std::wstring>& args,
        double expected_duration_seconds,
        std::atomic<bool>* cancel_flag,
        const std::function<void(const FfmpegProgress&)>& on_progress) const;

private:
    std::filesystem::path FindBundledBinary(std::wstring_view filename) const;

    std::filesystem::path custom_ffmpeg_dir_;
};

} // namespace soniclite
