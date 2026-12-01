#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

namespace soniclite {

enum class LogLevel {
    Info = 0,
    Warning = 1,
    Error = 2
};

// Lightweight thread-safe local diagnostic logger with automatic size rotation.
// Sanitizes sensitive patterns (e.g., URL userinfo) before writing.
class Logger {
public:
    static Logger& Instance();

    void Initialize(const std::filesystem::path& log_file_path,
                    std::uint64_t max_file_bytes = 1024ULL * 1024ULL);

    void Log(LogLevel level, std::wstring_view message);
    void Info(std::wstring_view message) { Log(LogLevel::Info, message); }
    void Warn(std::wstring_view message) { Log(LogLevel::Warning, message); }
    void Error(std::wstring_view message) { Log(LogLevel::Error, message); }

    std::filesystem::path CurrentLogPath() const;

    static std::string RedactSensitiveText(std::string_view text);

private:
    Logger() = default;
    void RotateIfNeededLocked();

    mutable std::mutex mutex_;
    std::filesystem::path log_path_;
    std::uint64_t max_bytes_ = 1024ULL * 1024ULL;
    bool initialized_ = false;
};

} // namespace soniclite
