#include "app/app_config.h"

#include <windows.h>
#include <shlobj.h>

#include <system_error>

namespace soniclite {

namespace {

std::filesystem::path GetKnownFolderOrFallback(REFKNOWNFOLDERID folder_id,
                                               const std::filesystem::path& fallback) {
    PWSTR raw_path = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(folder_id, KF_FLAG_CREATE, nullptr, &raw_path);
    if (SUCCEEDED(hr) && raw_path != nullptr) {
        std::filesystem::path result(raw_path);
        CoTaskMemFree(raw_path);
        return result;
    }
    if (raw_path != nullptr) {
        CoTaskMemFree(raw_path);
    }
    return fallback;
}

void EnsureDirectoryExists(const std::filesystem::path& dir) {
    std::error_code ec;
    if (!dir.empty() && !std::filesystem::exists(dir, ec)) {
        std::filesystem::create_directories(dir, ec);
    }
}

} // namespace

const BuildInfo& GetBuildInfo() noexcept {
    static constexpr BuildInfo info{
        L"SonicLite Converter",
        L"1.0.0",
#if defined(_M_X64) || defined(__x86_64__)
        L"x64 (64-bit)",
        L"win64",
        64U,
#elif defined(_M_IX86) || defined(__i386__)
        L"x86 (32-bit)",
        L"win32",
        32U,
#elif defined(_M_ARM64) || defined(__aarch64__)
        L"ARM64 (64-bit)",
        L"arm64",
        64U,
#else
        L"Unknown",
        L"unknown",
        static_cast<std::uint32_t>(sizeof(void*) * 8),
#endif
#if defined(_MSC_VER)
        L"MSVC",
#elif defined(__MINGW32__) || defined(__MINGW64__)
        L"MinGW-w64",
#elif defined(__clang__)
        L"Clang",
#else
        L"Unknown C++20",
#endif
#if defined(_DEBUG) || !defined(NDEBUG)
        L"Debug",
#else
        L"Release",
#endif
        L"Windows 10 / 11"
    };
    return info;
}

std::filesystem::path GetExecutableDirectory() {
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;) {
        const DWORD len = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (len == 0) {
            return std::filesystem::current_path();
        }
        if (len < buffer.size()) {
            buffer.resize(len);
            return std::filesystem::path(buffer).parent_path();
        }
        if (buffer.size() >= 32768) {
            buffer.resize(len);
            return std::filesystem::path(buffer).parent_path();
        }
        buffer.resize(buffer.size() * 2);
    }
}

std::filesystem::path GetAppDataDirectory() {
    const auto roaming = GetKnownFolderOrFallback(FOLDERID_RoamingAppData, GetExecutableDirectory());
    auto app_dir = roaming / L"SonicLite Converter";
    EnsureDirectoryExists(app_dir);
    return app_dir;
}

std::filesystem::path GetDefaultOutputDirectory() {
    const auto music = GetKnownFolderOrFallback(FOLDERID_Music, GetAppDataDirectory());
    auto out_dir = music / L"SonicLite";
    EnsureDirectoryExists(out_dir);
    return out_dir;
}

std::filesystem::path GetLogsDirectory() {
    auto dir = GetAppDataDirectory() / L"logs";
    EnsureDirectoryExists(dir);
    return dir;
}

std::filesystem::path GetTempWorkDirectory() {
    std::error_code ec;
    auto base = std::filesystem::temp_directory_path(ec);
    if (ec || base.empty()) {
        base = GetAppDataDirectory();
    }
    auto dir = base / L"SonicLiteConverter";
    EnsureDirectoryExists(dir);
    return dir;
}

std::filesystem::path GetDatabasePath() {
    return GetAppDataDirectory() / L"soniclite.db";
}

std::filesystem::path GetSettingsPath() {
    return GetAppDataDirectory() / L"settings.ini";
}

} // namespace soniclite
