#include "network/winhttp_client.h"

#include "network/url_policy.h"
#include "utilities/path_utils.h"

#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cwctype>
#include <fstream>
#include <mutex>
#include <system_error>
#include <thread>

namespace soniclite {

namespace {

class ScopedHInternet {
public:
    ScopedHInternet() = default;
    explicit ScopedHInternet(HINTERNET h) noexcept : handle_(h) {}
    ~ScopedHInternet() { Reset(); }

    ScopedHInternet(const ScopedHInternet&) = delete;
    ScopedHInternet& operator=(const ScopedHInternet&) = delete;

    HINTERNET Get() const noexcept {
        std::lock_guard<std::mutex> lock(mtx_);
        return handle_;
    }
    bool Valid() const noexcept {
        std::lock_guard<std::mutex> lock(mtx_);
        return handle_ != nullptr;
    }

    void Reset(HINTERNET h = nullptr) noexcept {
        HINTERNET to_close = nullptr;
        {
            std::lock_guard<std::mutex> lock(mtx_);
            to_close = handle_;
            handle_ = h;
        }
        if (to_close != nullptr) {
            WinHttpCloseHandle(to_close);
        }
    }

private:
    mutable std::mutex mtx_;
    HINTERNET handle_ = nullptr;
};

// Watches cancel_flag and closes active request handle immediately to abort blocking WinHTTP I/O
class HttpCancelWatcher {
public:
    HttpCancelWatcher(ScopedHInternet& request, std::atomic<bool>* cancel_flag)
        : request_(request), cancel_flag_(cancel_flag) {
        if (cancel_flag_ != nullptr) {
            thread_ = std::thread([this]() {
                std::unique_lock<std::mutex> lock(mtx_);
                while (!stopped_) {
                    if (cancel_flag_->load(std::memory_order_relaxed)) {
                        request_.Reset();
                        break;
                    }
                    cv_.wait_for(lock, std::chrono::milliseconds(50), [this]() { return stopped_; });
                }
            });
        }
    }

    ~HttpCancelWatcher() {
        {
            std::lock_guard<std::mutex> lock(mtx_);
            stopped_ = true;
        }
        cv_.notify_all();
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    HttpCancelWatcher(const HttpCancelWatcher&) = delete;
    HttpCancelWatcher& operator=(const HttpCancelWatcher&) = delete;

private:
    ScopedHInternet& request_;
    std::atomic<bool>* cancel_flag_ = nullptr;
    std::mutex mtx_;
    std::condition_variable cv_;
    bool stopped_ = false;
    std::thread thread_;
};

std::wstring ToLowerWide(std::wstring_view s) {
    std::wstring out;
    out.reserve(s.size());
    for (wchar_t ch : s) {
        out.push_back(static_cast<wchar_t>(std::towlower(ch)));
    }
    return out;
}

std::wstring QueryHeaderString(HINTERNET request, DWORD info_level) {
    DWORD size_bytes = 0;
    WinHttpQueryHeaders(request, info_level, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size_bytes, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size_bytes == 0) {
        return {};
    }
    std::wstring buf(size_bytes / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, info_level, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &size_bytes, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    buf.resize(size_bytes / sizeof(wchar_t));
    while (!buf.empty() && buf.back() == L'\0') {
        buf.pop_back();
    }
    return buf;
}

std::wstring ExtractStemFromParsedPath(std::wstring_view path_and_query) {
    std::wstring_view p = path_and_query;
    const auto q = p.find(L'?');
    if (q != std::wstring_view::npos) p = p.substr(0, q);
    const auto slash = p.rfind(L'/');
    if (slash != std::wstring_view::npos && slash + 1 < p.size()) {
        std::filesystem::path leaf(p.substr(slash + 1));
        return SanitizeFileName(leaf.stem().wstring(), L"downloaded_media");
    }
    return L"downloaded_media";
}

} // namespace

WinHttpClient::WinHttpClient(HttpDownloadConfig config) : config_(config) {}

bool WinHttpClient::IsAllowedMediaContentType(std::wstring_view content_type) {
    if (content_type.empty()) {
        return true; // Some direct static media servers omit Content-Type; FFprobe validates actual media bytes
    }
    std::wstring lower = ToLowerWide(TrimWhitespace(content_type));
    const auto semi = lower.find(L';');
    if (semi != std::wstring::npos) {
        lower = TrimWhitespace(lower.substr(0, semi));
    }

    if (lower.starts_with(L"audio/") || lower.starts_with(L"video/")) {
        return true;
    }
    if (lower == L"application/ogg" ||
        lower == L"application/octet-stream" ||
        lower == L"binary/octet-stream") {
        return true;
    }
    return false;
}

DownloadResult WinHttpClient::DownloadAuthorizedMedia(
    const std::wstring& url,
    const std::filesystem::path& temp_dir,
    std::atomic<bool>* cancel_flag,
    const std::function<void(double percent)>& on_progress) const {

    DownloadResult result{};
    if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
        result.cancelled = true;
        result.error_message = L"Task cancelled.";
        return result;
    }

    ScopedHInternet session(WinHttpOpen(
        L"SonicLiteConverter/1.0 (Windows; Native WinHTTP)",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0));
    if (!session.Valid()) {
        result.error_message = L"Failed to initialize WinHTTP session.";
        return result;
    }

    // Configure strict timeouts (resolve, connect, send, receive)
    WinHttpSetTimeouts(
        session.Get(),
        static_cast<int>(config_.connect_timeout_ms),
        static_cast<int>(config_.connect_timeout_ms),
        static_cast<int>(config_.connect_timeout_ms),
        static_cast<int>(config_.read_timeout_ms));

    std::wstring current_url = url;
    ScopedHInternet connection;
    ScopedHInternet request;
    ParsedUrl final_parsed{};

    for (int hop = 0; hop <= config_.max_redirects; ++hop) {
        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            result.cancelled = true;
            result.error_message = L"Task cancelled.";
            return result;
        }

        // Validate destination policy (and revalidate after EVERY redirect!)
        const auto policy = UrlPolicy::EvaluateUrl(current_url, config_.enforce_ssrf_policy);
        if (!policy.Allowed()) {
            result.error_message = policy.message;
            return result;
        }
        final_parsed = policy.parsed;

        connection.Reset(WinHttpConnect(
            session.Get(),
            final_parsed.host.c_str(),
            static_cast<INTERNET_PORT>(final_parsed.port),
            0));
        if (!connection.Valid()) {
            result.error_message = L"Unable to connect to remote host.";
            return result;
        }

        // TLS validation remains strictly enabled for HTTPS (never pass ignore-cert flags)
        const DWORD req_flags = final_parsed.is_https ? WINHTTP_FLAG_SECURE : 0;
        request.Reset(WinHttpOpenRequest(
            connection.Get(),
            L"GET",
            final_parsed.path_and_query.c_str(),
            nullptr,
            WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            req_flags));
        if (!request.Valid()) {
            result.error_message = L"Failed to create HTTP request.";
            return result;
        }

        // Disable automatic redirects so we explicitly validate every redirect destination against SSRF policy
        DWORD redirect_policy = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(request.Get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

        // Abort blocking WinHTTP calls promptly if cancellation is requested
        HttpCancelWatcher cancel_watcher(request, cancel_flag);

        if (!WinHttpSendRequest(request.Get(),
                                WINHTTP_NO_ADDITIONAL_HEADERS,
                                0,
                                WINHTTP_NO_REQUEST_DATA,
                                0,
                                0,
                                0) ||
            !WinHttpReceiveResponse(request.Get(), nullptr)) {
            if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
                result.cancelled = true;
                result.error_message = L"Task cancelled.";
                return result;
            }
            const DWORD err = GetLastError();
            if (err == ERROR_WINHTTP_TIMEOUT) {
                result.error_message = L"Network timeout while contacting remote server.";
            } else if (err == ERROR_WINHTTP_SECURE_FAILURE) {
                result.error_message = L"TLS certificate validation failed for the remote server.";
            } else {
                result.error_message = L"Network request failed (WinHTTP error " + std::to_wstring(err) + L").";
            }
            return result;
        }

        DWORD status_code = 0;
        DWORD status_size = sizeof(status_code);
        if (!WinHttpQueryHeaders(request.Get(),
                                 WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX,
                                 &status_code,
                                 &status_size,
                                 WINHTTP_NO_HEADER_INDEX)) {
            result.error_message = L"Failed to read HTTP response status.";
            return result;
        }

        // Handle redirects manually with full revalidation
        if (status_code == 301 || status_code == 302 || status_code == 303 ||
            status_code == 307 || status_code == 308) {
            if (hop >= config_.max_redirects) {
                result.error_message = L"Too many HTTP redirects.";
                return result;
            }
            const std::wstring location = QueryHeaderString(request.Get(), WINHTTP_QUERY_LOCATION);
            if (location.empty()) {
                result.error_message = L"HTTP redirect missing Location header.";
                return result;
            }
            current_url = UrlPolicy::ResolveRedirectUrl(final_parsed, location);
            if (current_url.empty()) {
                result.error_message = L"Invalid redirect destination URL.";
                return result;
            }
            continue;
        }

        if (status_code == 401 || status_code == 403) {
            result.error_message = L"Download not authorized (HTTP " + std::to_wstring(status_code) + L").";
            return result;
        }
        if (status_code < 200 || status_code >= 300) {
            result.error_message = L"Remote server returned HTTP error " + std::to_wstring(status_code) + L".";
            return result;
        }

        // HTTP 2xx reached — validate Content-Type and Content-Length
        const std::wstring content_type = QueryHeaderString(request.Get(), WINHTTP_QUERY_CONTENT_TYPE);
        if (!IsAllowedMediaContentType(content_type)) {
            result.error_message = L"Unsupported remote content type (" + content_type +
                                   L"). Expected a direct audio or video media file.";
            return result;
        }

        std::uint64_t expected_length = 0;
        const std::wstring content_length_str = QueryHeaderString(request.Get(), WINHTTP_QUERY_CONTENT_LENGTH);
        if (!content_length_str.empty()) {
            try {
                expected_length = std::stoull(content_length_str);
            } catch (...) {
                expected_length = 0;
            }
            if (expected_length > config_.max_download_bytes) {
                result.error_message = L"Remote file exceeds the maximum allowed download size (" +
                                       FormatByteSize(config_.max_download_bytes) + L").";
                return result;
            }
        }

        // Check disk space before writing temp download
        if (!CanWriteToDirectory(temp_dir)) {
            result.error_message = L"Temporary download directory is not writable.";
            return result;
        }
        const std::uint64_t required_disk = expected_length > 0 ? expected_length + (4ULL * 1024ULL * 1024ULL) : (16ULL * 1024ULL * 1024ULL);
        if (!HasSufficientDiskSpace(temp_dir, required_disk)) {
            result.error_message = L"Insufficient disk space to download remote media file.";
            return result;
        }

        // Stream download to an unpredictable temporary file
        const auto temp_file = CreateUniqueTempFilePath(temp_dir, L".soniclite_dl_", L".media");
        std::ofstream ofs(temp_file, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            result.error_message = L"Failed to create temporary file for download.";
            return result;
        }

        std::array<char, 16384> buffer{};
        std::uint64_t total_read = 0;
        bool stream_error = false;

        for (;;) {
            if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
                ofs.close();
                std::error_code ec;
                std::filesystem::remove(temp_file, ec);
                result.cancelled = true;
                result.error_message = L"Task cancelled.";
                return result;
            }

            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(request.Get(), &avail)) {
                stream_error = true;
                break;
            }
            if (avail == 0) {
                break; // EOF
            }

            const DWORD chunk = std::min<DWORD>(avail, static_cast<DWORD>(buffer.size()));
            DWORD read_now = 0;
            if (!WinHttpReadData(request.Get(), buffer.data(), chunk, &read_now)) {
                stream_error = true;
                break;
            }
            if (read_now == 0) {
                break;
            }

            total_read += read_now;
            if (total_read > config_.max_download_bytes) {
                ofs.close();
                std::error_code ec;
                std::filesystem::remove(temp_file, ec);
                result.error_message = L"Download exceeded maximum allowed size (" +
                                       FormatByteSize(config_.max_download_bytes) + L").";
                return result;
            }

            ofs.write(buffer.data(), static_cast<std::streamsize>(read_now));
            if (!ofs.good()) {
                stream_error = true;
                break;
            }

            if (on_progress && expected_length > 0) {
                const double pct = std::min(100.0, (static_cast<double>(total_read) / static_cast<double>(expected_length)) * 100.0);
                on_progress(pct);
            }
        }

        ofs.close();

        if (cancel_flag != nullptr && cancel_flag->load(std::memory_order_relaxed)) {
            std::error_code ec;
            std::filesystem::remove(temp_file, ec);
            result.cancelled = true;
            result.error_message = L"Task cancelled.";
            return result;
        }

        if (stream_error || total_read == 0) {
            const DWORD err = GetLastError();
            std::error_code ec;
            std::filesystem::remove(temp_file, ec);
            if (err == ERROR_WINHTTP_TIMEOUT) {
                result.error_message = L"Network timeout while downloading remote media.";
            } else {
                result.error_message = L"Failed to download remote media file completely.";
            }
            return result;
        }

        result.success = true;
        result.local_temp_file = temp_file;
        result.suggested_stem = ExtractStemFromParsedPath(final_parsed.path_and_query);
        return result;
    }

    result.error_message = L"Too many HTTP redirects.";
    return result;
}

} // namespace soniclite
