#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace soniclite {

struct BuildInfo {
    std::wstring_view app_name;
    std::wstring_view version;
    std::wstring_view architecture;
    std::wstring_view arch_dir;
    std::uint32_t pointer_bits;
    std::wstring_view compiler;
    std::wstring_view build_type;
    std::wstring_view min_windows;
};

// Compile-time architecture and build metadata
const BuildInfo& GetBuildInfo() noexcept;

// Per-user application data paths (%APPDATA%\SonicLite Converter)
std::filesystem::path GetExecutableDirectory();
std::filesystem::path GetAppDataDirectory();
std::filesystem::path GetDefaultOutputDirectory();
std::filesystem::path GetLogsDirectory();
std::filesystem::path GetTempWorkDirectory();
std::filesystem::path GetDatabasePath();
std::filesystem::path GetSettingsPath();

} // namespace soniclite
