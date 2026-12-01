#pragma once

#include "core/conversion_service.h"
#include "database/database.h"

#include <filesystem>
#include <string>

namespace soniclite {

struct AppSettings {
    // General
    std::filesystem::path default_output_dir;
    bool confirm_before_overwrite = true;
    bool remember_last_format = true;
    bool remember_last_folder = true;
    std::filesystem::path last_input_folder;

    // Conversion defaults
    ConversionProfile default_profile;

    // Performance
    int max_worker_count = 2;             // 1..4
    int max_concurrent_ffmpeg = 2;        // 1..4
    std::filesystem::path temp_directory;
    bool cleanup_temp_files = true;
    int max_download_mb = 250;            // 10..2048 MB

    // Appearance
    std::wstring theme = L"system";       // Standard Windows theme by default

    static AppSettings MakeDefaults();
    void ClampToSafeBounds();
};

class SettingsStore {
public:
    explicit SettingsStore(Database& db);

    AppSettings Load() const;
    bool Save(const AppSettings& settings) const;

private:
    bool PutString(const std::string& key, const std::wstring& value) const;
    bool GetString(const std::string& key, std::wstring& out_value) const;

    Database& db_;
};

} // namespace soniclite
