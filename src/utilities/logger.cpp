#include "utilities/logger.h"

#include "utilities/path_utils.h"

#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace soniclite {

namespace {

std::string CurrentUtcTimestampIso() {
    const auto now = std::chrono::system_clock::now();
    const std::time_t tt = std::chrono::system_clock::to_time_t(now);
    std::tm utc_tm{};
    gmtime_s(&utc_tm, &tt);
    std::ostringstream oss;
    oss << std::put_time(&utc_tm, "%Y-%m-%dT%H:%M:%SZ");
    return oss.str();
}

const char* LevelToTag(LogLevel level) noexcept {
    switch (level) {
        case LogLevel::Info:    return "INFO";
        case LogLevel::Warning: return "WARN";
        case LogLevel::Error:   return "ERROR";
    }
    return "INFO";
}

} // namespace

Logger& Logger::Instance() {
    static Logger instance;
    return instance;
}

void Logger::Initialize(const std::filesystem::path& log_file_path, std::uint64_t max_file_bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    log_path_ = log_file_path;
    max_bytes_ = max_file_bytes > 4096 ? max_file_bytes : 4096;
    std::error_code ec;
    const auto parent = log_path_.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        std::filesystem::create_directories(parent, ec);
    }
    initialized_ = !log_path_.empty();
}

std::filesystem::path Logger::CurrentLogPath() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return log_path_;
}

std::string Logger::RedactSensitiveText(std::string_view text) {
    std::string out(text);
    // Redact embedded URL credentials: scheme://user:pass@host -> scheme://***@host
    size_t pos = 0;
    while ((pos = out.find("://", pos)) != std::string::npos) {
        const size_t start = pos + 3;
        const size_t end = out.find_first_of(" /\\?#\r\n", start);
        const size_t at = out.find('@', start);
        if (at != std::string::npos && (end == std::string::npos || at < end)) {
            out.replace(start, at - start, "***");
            pos = start + 4;
        } else {
            pos = start;
        }
    }
    return out;
}

void Logger::RotateIfNeededLocked() {
    if (log_path_.empty()) return;
    std::error_code ec;
    if (!std::filesystem::exists(log_path_, ec)) return;
    const auto sz = std::filesystem::file_size(log_path_, ec);
    if (ec || sz < max_bytes_) return;

    auto rotated = log_path_;
    rotated += L".1";
    std::filesystem::remove(rotated, ec);
    std::filesystem::rename(log_path_, rotated, ec);
}

void Logger::Log(LogLevel level, std::wstring_view message) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_ || log_path_.empty()) {
        return;
    }

    RotateIfNeededLocked();

    std::ofstream ofs(log_path_, std::ios::binary | std::ios::app);
    if (!ofs) {
        return;
    }
    const std::string sanitized = RedactSensitiveText(WideToUtf8(message));
    ofs << "[" << CurrentUtcTimestampIso() << "] [" << LevelToTag(level) << "] " << sanitized << "\n";
}

} // namespace soniclite
