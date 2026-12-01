#pragma once

#include "tasks/worker_pool.h"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace soniclite {

struct HttpDownloadConfig {
    std::uint64_t max_download_bytes = 250ULL * 1024ULL * 1024ULL; // 250 MB default limit
    std::uint32_t connect_timeout_ms = 15000;
    std::uint32_t read_timeout_ms = 30000;
    int max_redirects = 5;
    bool enforce_ssrf_policy = true; // Always true in production; test harness may inspect redirects
};

class WinHttpClient {
public:
    explicit WinHttpClient(HttpDownloadConfig config = {});

    // Check if an HTTP Content-Type header represents downloadable media (not HTML/executable)
    static bool IsAllowedMediaContentType(std::wstring_view content_type);

    // Safely download an authorized direct media URL into an unpredictable temp file in temp_dir.
    // Validates scheme, hostname, resolved IP (SSRF), every redirect hop, TLS certificates,
    // Content-Type, Content-Length, max download size, timeouts, and cancellation.
    DownloadResult DownloadAuthorizedMedia(
        const std::wstring& url,
        const std::filesystem::path& temp_dir,
        std::atomic<bool>* cancel_flag = nullptr,
        const std::function<void(double percent)>& on_progress = nullptr) const;

private:
    HttpDownloadConfig config_;
};

} // namespace soniclite
