#include "ffmpeg/ffmpeg_runner.h"

#include "app/app_config.h"
#include "utilities/path_utils.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <sstream>
#include <thread>

namespace soniclite {

namespace {

class ScopedHandle {
public:
    ScopedHandle() = default;
    explicit ScopedHandle(HANDLE h) noexcept : handle_(h) {}
    ~ScopedHandle() { Reset(); }

    ScopedHandle(const ScopedHandle&) = delete;
    ScopedHandle& operator=(const ScopedHandle&) = delete;

    ScopedHandle(ScopedHandle&& other) noexcept : handle_(other.handle_) {
        other.handle_ = nullptr;
    }
    ScopedHandle& operator=(ScopedHandle&& other) noexcept {
        if (this != &other) {
            Reset();
            handle_ = other.handle_;
            other.handle_ = nullptr;
        }
        return *this;
    }

    HANDLE Get() const noexcept { return handle_; }
    bool Valid() const noexcept { return handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE; }

    void Reset(HANDLE new_handle = nullptr) noexcept {
        if (Valid()) {
            CloseHandle(handle_);
        }
        handle_ = new_handle;
    }

private:
    HANDLE handle_ = nullptr;
};

void ReadPipeToString(HANDLE pipe,
                      std::string& destination,
                      size_t max_bytes,
                      const std::function<void(std::string_view)>& on_line) {
    std::array<char, 4096> buffer{};
    std::string line_buf;
    DWORD bytes_read = 0;

    while (ReadFile(pipe, buffer.data(), static_cast<DWORD>(buffer.size()), &bytes_read, nullptr) && bytes_read > 0) {
        if (destination.size() < max_bytes) {
            const size_t to_append = std::min<size_t>(bytes_read, max_bytes - destination.size());
            destination.append(buffer.data(), to_append);
        }

        if (on_line) {
            line_buf.append(buffer.data(), bytes_read);
            size_t pos = 0;
            while ((pos = line_buf.find('\n')) != std::string::npos) {
                std::string_view line(line_buf.data(), pos);
                if (!line.empty() && line.back() == '\r') {
                    line.remove_suffix(1);
                }
                on_line(line);
                line_buf.erase(0, pos + 1);
            }
        }
    }

    if (on_line && !line_buf.empty()) {
        std::string_view tail(line_buf);
        if (tail.back() == '\r') {
            tail.remove_suffix(1);
        }
        on_line(tail);
    }
}

double ParseHmsTimeToSeconds(std::string_view text) {
    // Format: HH:MM:SS.uuuuuu
    const auto c1 = text.find(':');
    if (c1 == std::string_view::npos) return -1.0;
    const auto c2 = text.find(':', c1 + 1);
    if (c2 == std::string_view::npos) return -1.0;

    try {
        const double h = std::stod(std::string(text.substr(0, c1)));
        const double m = std::stod(std::string(text.substr(c1 + 1, c2 - c1 - 1)));
        const double s = std::stod(std::string(text.substr(c2 + 1)));
        if (h < 0 || m < 0 || s < 0) return -1.0;
        return h * 3600.0 + m * 60.0 + s;
    } catch (...) {
        return -1.0;
    }
}

} // namespace

std::wstring QuoteWindowsArgument(std::wstring_view arg) {
    if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring_view::npos) {
        return std::wstring(arg);
    }

    std::wstring quoted;
    quoted.reserve(arg.size() + 4);
    quoted.push_back(L'"');

    size_t backslashes = 0;
    for (wchar_t ch : arg) {
        if (ch == L'\\') {
            ++backslashes;
        } else if (ch == L'"') {
            quoted.append(backslashes * 2 + 1, L'\\');
            quoted.push_back(L'"');
            backslashes = 0;
        } else {
            if (backslashes > 0) {
                quoted.append(backslashes, L'\\');
                backslashes = 0;
            }
            quoted.push_back(ch);
        }
    }

    if (backslashes > 0) {
        quoted.append(backslashes * 2, L'\\');
    }
    quoted.push_back(L'"');
    return quoted;
}

std::wstring BuildWindowsCommandLine(const std::filesystem::path& executable,
                                     const std::vector<std::wstring>& args) {
    std::wstring cmd = QuoteWindowsArgument(executable.wstring());
    for (const auto& arg : args) {
        cmd.push_back(L' ');
        cmd += QuoteWindowsArgument(arg);
    }
    return cmd;
}

FfmpegRunner::FfmpegRunner(std::filesystem::path custom_ffmpeg_dir)
    : custom_ffmpeg_dir_(std::move(custom_ffmpeg_dir)) {}

std::filesystem::path FfmpegRunner::FindBundledBinary(std::wstring_view filename) const {
    std::error_code ec;
    const std::wstring name(filename);

    if (!custom_ffmpeg_dir_.empty()) {
        auto candidate = custom_ffmpeg_dir_ / name;
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }

    // Check explicit environment override (useful for automated CI/CTest)
    wchar_t env_buf[1024]{};
    const DWORD env_len = GetEnvironmentVariableW(L"SONICLITE_FFMPEG_DIR", env_buf, ARRAYSIZE(env_buf));
    if (env_len > 0 && env_len < ARRAYSIZE(env_buf)) {
        auto candidate = std::filesystem::path(env_buf) / name;
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }

    const auto exe_dir = GetExecutableDirectory();
    const auto arch_dir = std::wstring(GetBuildInfo().arch_dir);

    const std::array<std::filesystem::path, 5> search_candidates = {
        exe_dir / L"ffmpeg" / name,
        exe_dir / name,
        exe_dir.parent_path() / L"ffmpeg" / name,
        exe_dir.parent_path().parent_path().parent_path() / L"external" / L"ffmpeg" / arch_dir / name,
        exe_dir.parent_path().parent_path().parent_path().parent_path() / L"external" / L"ffmpeg" / arch_dir / name
    };

    for (const auto& candidate : search_candidates) {
        if (!candidate.empty() && std::filesystem::is_regular_file(candidate, ec)) {
            return candidate.lexically_normal();
        }
    }
    return {};
}

std::filesystem::path FfmpegRunner::ResolveFfmpegPath() const {
    return FindBundledBinary(L"ffmpeg.exe");
}

std::filesystem::path FfmpegRunner::ResolveFfprobePath() const {
    return FindBundledBinary(L"ffprobe.exe");
}

ProcessResult FfmpegRunner::RunProcessSafe(
    const std::filesystem::path& executable,
    const std::vector<std::wstring>& args,
    std::atomic<bool>* cancel_flag,
    std::uint32_t timeout_ms,
    const std::function<void(std::string_view)>& on_stdout_line) {

    ProcessResult result{};
    std::error_code ec;
    if (executable.empty() || !std::filesystem::is_regular_file(executable, ec)) {
        result.launch_error = L"Executable not found: " + executable.wstring();
        return result;
    }

    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;

    HANDLE stdout_read_raw = nullptr;
    HANDLE stdout_write_raw = nullptr;
    HANDLE stderr_read_raw = nullptr;
    HANDLE stderr_write_raw = nullptr;

    if (!CreatePipe(&stdout_read_raw, &stdout_write_raw, &sa, 0)) {
        result.launch_error = L"Failed to create stdout pipe.";
        return result;
    }
    ScopedHandle stdout_read(stdout_read_raw);
    ScopedHandle stdout_write(stdout_write_raw);

    if (!CreatePipe(&stderr_read_raw, &stderr_write_raw, &sa, 0)) {
        result.launch_error = L"Failed to create stderr pipe.";
        return result;
    }
    ScopedHandle stderr_read(stderr_read_raw);
    ScopedHandle stderr_write(stderr_write_raw);

    // Ensure our read ends are NOT inherited by child processes
    SetHandleInformation(stdout_read.Get(), HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(stderr_read.Get(), HANDLE_FLAG_INHERIT, 0);

    // Create a Job Object with KILL_ON_JOB_CLOSE so child processes can never be orphaned
    ScopedHandle job(CreateJobObjectW(nullptr, nullptr));
    if (job.Valid()) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli{};
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job.Get(), JobObjectExtendedLimitInformation, &jeli, sizeof(jeli));
    }

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = stdout_write.Get();
    si.hStdError = stderr_write.Get();
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi{};
    std::wstring cmdline = BuildWindowsCommandLine(executable, args);
    std::vector<wchar_t> cmd_mutable(cmdline.begin(), cmdline.end());
    cmd_mutable.push_back(L'\0');

    // Create suspended briefly so we can assign to Job Object before the child executes
    const DWORD flags = CREATE_NO_WINDOW | CREATE_SUSPENDED;
    const BOOL created = CreateProcessW(
        executable.c_str(),
        cmd_mutable.data(),
        nullptr,
        nullptr,
        TRUE,
        flags,
        nullptr,
        nullptr,
        &si,
        &pi);

    // Close child-side write handles in parent immediately so EOF is observed on exit
    stdout_write.Reset();
    stderr_write.Reset();

    if (!created) {
        const DWORD err = GetLastError();
        result.launch_error = L"Failed to launch process (Win32 error " + std::to_wstring(err) + L").";
        return result;
    }

    ScopedHandle proc_handle(pi.hProcess);
    ScopedHandle thread_handle(pi.hThread);
    result.launched = true;

    if (job.Valid()) {
        AssignProcessToJobObject(job.Get(), proc_handle.Get());
    }
    ResumeThread(thread_handle.Get());
    thread_handle.Reset();

    // Read stdout & stderr concurrently on dedicated threads to prevent pipe deadlocks
    constexpr size_t kMaxCapturedBytes = 2 * 1024 * 1024;
    std::thread t_out([&]() {
        ReadPipeToString(stdout_read.Get(), result.stdout_output, kMaxCapturedBytes, on_stdout_line);
    });
    std::thread t_err([&]() {
        ReadPipeToString(stderr_read.Get(), result.stderr_output, kMaxCapturedBytes, nullptr);
    });

    const auto start_time = std::chrono::steady_clock::now();
    for (;;) {
        const DWORD wait = WaitForSingleObject(proc_handle.Get(), 50);
        if (wait == WAIT_OBJECT_0) {
            break;
        }
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            result.cancelled = true;
            if (job.Valid()) {
                TerminateJobObject(job.Get(), 1);
            }
            TerminateProcess(proc_handle.Get(), 1);
            WaitForSingleObject(proc_handle.Get(), 2000);
            break;
        }
        if (timeout_ms > 0) {
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start_time).count();
            if (elapsed >= static_cast<long long>(timeout_ms)) {
                result.timed_out = true;
                if (job.Valid()) {
                    TerminateJobObject(job.Get(), 1);
                }
                TerminateProcess(proc_handle.Get(), 1);
                WaitForSingleObject(proc_handle.Get(), 2000);
                break;
            }
        }
    }

    DWORD exit_code = 1;
    if (GetExitCodeProcess(proc_handle.Get(), &exit_code)) {
        result.exit_code = static_cast<std::uint32_t>(exit_code);
    }

    if (t_out.joinable()) t_out.join();
    if (t_err.joinable()) t_err.join();

    return result;
}

FfmpegDiagnostics FfmpegRunner::RunDiagnostics() const {
    FfmpegDiagnostics diag{};
    diag.ffmpeg_path = ResolveFfmpegPath();
    diag.ffprobe_path = ResolveFfprobePath();
    diag.ffmpeg_found = !diag.ffmpeg_path.empty();
    diag.ffprobe_found = !diag.ffprobe_path.empty();

    if (!diag.ffmpeg_found) {
        diag.error_message = L"FFmpeg executable not found for architecture " +
                             std::wstring(GetBuildInfo().architecture) + L".";
        return diag;
    }

    const auto ver_res = RunProcessSafe(diag.ffmpeg_path, {L"-version"}, nullptr, 10000);
    if (!ver_res.launched || ver_res.exit_code != 0) {
        diag.error_message = L"Failed to execute FFmpeg version check.";
        return diag;
    }

    {
        std::istringstream iss(ver_res.stdout_output);
        std::string line;
        if (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            diag.version_line = Utf8ToWide(line);
        }
        if (ver_res.stdout_output.find("--enable-gpl") != std::string::npos) {
            diag.license_summary = L"GPL (contains --enable-gpl)";
        } else {
            diag.license_summary = L"LGPL (no --enable-gpl flag detected)";
        }
    }

    const auto enc_res = RunProcessSafe(diag.ffmpeg_path, {L"-hide_banner", L"-encoders"}, nullptr, 10000);
    if (enc_res.launched && enc_res.exit_code == 0) {
        std::istringstream iss(enc_res.stdout_output);
        std::string line;
        bool past_divider = false;
        while (std::getline(iss, line)) {
            if (!past_divider) {
                if (line.find("------") != std::string::npos) {
                    past_divider = true;
                }
                continue;
            }
            // Format: " A..... libmp3lame           MP3 (MPEG audio layer 3)"
            std::istringstream ls(line);
            std::string flags;
            std::string name;
            if (ls >> flags >> name) {
                if (!flags.empty() && flags[0] == 'A') {
                    diag.available_encoders.insert(Utf8ToWide(name));
                }
            }
        }
    }

    return diag;
}

ProcessResult FfmpegRunner::RunConversion(
    const std::vector<std::wstring>& args,
    double expected_duration_seconds,
    std::atomic<bool>* cancel_flag,
    const std::function<void(const FfmpegProgress&)>& on_progress) const {

    const auto ffmpeg_path = ResolveFfmpegPath();
    if (ffmpeg_path.empty()) {
        ProcessResult r{};
        r.launch_error = L"FFmpeg executable not found.";
        return r;
    }

    FfmpegProgress current{};
    auto line_handler = [&](std::string_view line) {
        const auto eq = line.find('=');
        if (eq == std::string_view::npos) {
            return;
        }
        const auto key = line.substr(0, eq);
        const auto val = line.substr(eq + 1);

        if (key == "out_time_us" || key == "out_time_ms") {
            std::int64_t us = 0;
            const auto [ptr, ec] = std::from_chars(val.data(), val.data() + val.size(), us);
            if (ec == std::errc() && us >= 0) {
                current.processed_seconds = static_cast<double>(us) / 1'000'000.0;
            }
        } else if (key == "out_time") {
            const double sec = ParseHmsTimeToSeconds(val);
            if (sec >= 0.0) {
                current.processed_seconds = sec;
            }
        } else if (key == "speed") {
            current.speed_text = TrimWhitespace(Utf8ToWide(val));
        } else if (key == "progress") {
            if (val == "end") {
                current.finished = true;
                current.percent = 100.0;
            } else if (expected_duration_seconds > 0.0) {
                const double pct = (current.processed_seconds / expected_duration_seconds) * 100.0;
                current.percent = std::clamp(pct, 0.0, 99.5);
            }
            if (on_progress) {
                on_progress(current);
            }
        }
    };

    return RunProcessSafe(ffmpeg_path, args, cancel_flag, 0, line_handler);
}

} // namespace soniclite
