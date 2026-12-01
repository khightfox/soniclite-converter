#include "settings/settings.h"

#include "app/app_config.h"
#include "tasks/worker_pool.h"

#include <sqlite3.h>

#include <algorithm>

namespace soniclite {

namespace {

int ParseIntOr(const std::wstring& text, int fallback) {
    try {
        return std::stoi(text);
    } catch (...) {
        return fallback;
    }
}

bool ParseBoolOr(const std::wstring& text, bool fallback) {
    if (text == L"1" || text == L"true") return true;
    if (text == L"0" || text == L"false") return false;
    return fallback;
}

} // namespace

AppSettings AppSettings::MakeDefaults() {
    AppSettings s{};
    s.default_output_dir = GetDefaultOutputDirectory();
    s.confirm_before_overwrite = true;
    s.remember_last_format = true;
    s.remember_last_folder = true;
    s.default_profile.format = OutputFormat::Mp3;
    ApplyQualityPreset(s.default_profile, QualityPreset::High);
    s.default_profile.sample_rate_hz = 44100;
    s.default_profile.channels = ChannelMode::PreserveOriginal;
    s.max_worker_count = kDefaultWorkerCount;
    s.max_concurrent_ffmpeg = kDefaultWorkerCount;
    s.temp_directory = GetTempWorkDirectory();
    s.cleanup_temp_files = true;
    s.max_download_mb = 250;
    s.theme = L"system";
    return s;
}

void AppSettings::ClampToSafeBounds() {
    max_worker_count = std::clamp(max_worker_count, kMinWorkerCount, kMaxWorkerCount);
    max_concurrent_ffmpeg = std::clamp(max_concurrent_ffmpeg, kMinWorkerCount, kMaxWorkerCount);
    max_download_mb = std::clamp(max_download_mb, 10, 2048);

    if (default_output_dir.empty()) {
        default_output_dir = GetDefaultOutputDirectory();
    }
    if (temp_directory.empty()) {
        temp_directory = GetTempWorkDirectory();
    }
    if (!ValidateConversionProfile(default_profile).valid) {
        default_profile = ConversionProfile{};
        ApplyQualityPreset(default_profile, QualityPreset::High);
    }
}

SettingsStore::SettingsStore(Database& db) : db_(db) {}

bool SettingsStore::PutString(const std::string& key, const std::wstring& value) const {
    SqlStatement stmt(
        db_.RawHandle(),
        "INSERT INTO app_settings(setting_key, setting_value) VALUES(?, ?) "
        "ON CONFLICT(setting_key) DO UPDATE SET setting_value = excluded.setting_value;");
    if (!stmt.Valid()) return false;
    stmt.BindText(1, key);
    stmt.BindWideText(2, value);
    return stmt.Step() == SQLITE_DONE;
}

bool SettingsStore::GetString(const std::string& key, std::wstring& out_value) const {
    SqlStatement stmt(db_.RawHandle(), "SELECT setting_value FROM app_settings WHERE setting_key = ?;");
    if (!stmt.Valid()) return false;
    stmt.BindText(1, key);
    if (stmt.Step() == SQLITE_ROW) {
        out_value = stmt.ColumnWideText(0);
        return true;
    }
    return false;
}

AppSettings SettingsStore::Load() const {
    AppSettings s = AppSettings::MakeDefaults();
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return s;
    }

    std::wstring val;
    if (GetString("general.default_output_dir", val) && !val.empty()) s.default_output_dir = val;
    if (GetString("general.confirm_before_overwrite", val)) s.confirm_before_overwrite = ParseBoolOr(val, true);
    if (GetString("general.remember_last_format", val)) s.remember_last_format = ParseBoolOr(val, true);
    if (GetString("general.remember_last_folder", val)) s.remember_last_folder = ParseBoolOr(val, true);
    if (GetString("general.last_input_folder", val)) s.last_input_folder = val;

    if (GetString("conversion.format", val)) {
        const int f = ParseIntOr(val, 0);
        if (f >= 0 && f <= 3) s.default_profile.format = static_cast<OutputFormat>(f);
    }
    if (GetString("conversion.preset", val)) {
        const int p = ParseIntOr(val, 2);
        if (p >= 0 && p <= 5) s.default_profile.preset = static_cast<QualityPreset>(p);
    }
    if (GetString("conversion.bitrate_kbps", val)) s.default_profile.bitrate_kbps = ParseIntOr(val, 192);
    if (GetString("conversion.vorbis_quality", val)) s.default_profile.vorbis_quality = ParseIntOr(val, 5);
    if (GetString("conversion.wav_depth", val)) {
        const int d = ParseIntOr(val, 0);
        if (d >= 0 && d <= 2) s.default_profile.wav_depth = static_cast<WavBitDepth>(d);
    }
    if (GetString("conversion.sample_rate_hz", val)) s.default_profile.sample_rate_hz = ParseIntOr(val, 44100);
    if (GetString("conversion.channels", val)) {
        const int c = ParseIntOr(val, 0);
        if (c >= 0 && c <= 2) s.default_profile.channels = static_cast<ChannelMode>(c);
    }

    if (GetString("performance.max_worker_count", val)) s.max_worker_count = ParseIntOr(val, 2);
    if (GetString("performance.max_concurrent_ffmpeg", val)) s.max_concurrent_ffmpeg = ParseIntOr(val, 2);
    if (GetString("performance.temp_directory", val) && !val.empty()) s.temp_directory = val;
    if (GetString("performance.cleanup_temp_files", val)) s.cleanup_temp_files = ParseBoolOr(val, true);
    if (GetString("performance.max_download_mb", val)) s.max_download_mb = ParseIntOr(val, 250);
    if (GetString("appearance.theme", val) && !val.empty()) s.theme = val;

    s.ClampToSafeBounds();
    return s;
}

bool SettingsStore::Save(const AppSettings& raw_settings) const {
    AppSettings s = raw_settings;
    s.ClampToSafeBounds();

    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return false;
    }

    if (!db_.ExecuteSimple("BEGIN IMMEDIATE TRANSACTION;")) {
        return false;
    }

    bool ok = true;
    ok &= PutString("general.default_output_dir", s.default_output_dir.wstring());
    ok &= PutString("general.confirm_before_overwrite", s.confirm_before_overwrite ? L"1" : L"0");
    ok &= PutString("general.remember_last_format", s.remember_last_format ? L"1" : L"0");
    ok &= PutString("general.remember_last_folder", s.remember_last_folder ? L"1" : L"0");
    ok &= PutString("general.last_input_folder", s.last_input_folder.wstring());

    ok &= PutString("conversion.format", std::to_wstring(static_cast<int>(s.default_profile.format)));
    ok &= PutString("conversion.preset", std::to_wstring(static_cast<int>(s.default_profile.preset)));
    ok &= PutString("conversion.bitrate_kbps", std::to_wstring(s.default_profile.bitrate_kbps));
    ok &= PutString("conversion.vorbis_quality", std::to_wstring(s.default_profile.vorbis_quality));
    ok &= PutString("conversion.wav_depth", std::to_wstring(static_cast<int>(s.default_profile.wav_depth)));
    ok &= PutString("conversion.sample_rate_hz", std::to_wstring(s.default_profile.sample_rate_hz));
    ok &= PutString("conversion.channels", std::to_wstring(static_cast<int>(s.default_profile.channels)));

    ok &= PutString("performance.max_worker_count", std::to_wstring(s.max_worker_count));
    ok &= PutString("performance.max_concurrent_ffmpeg", std::to_wstring(s.max_concurrent_ffmpeg));
    ok &= PutString("performance.temp_directory", s.temp_directory.wstring());
    ok &= PutString("performance.cleanup_temp_files", s.cleanup_temp_files ? L"1" : L"0");
    ok &= PutString("performance.max_download_mb", std::to_wstring(s.max_download_mb));
    ok &= PutString("appearance.theme", s.theme);

    if (!ok) {
        db_.ExecuteSimple("ROLLBACK;");
        return false;
    }
    return db_.ExecuteSimple("COMMIT;");
}

} // namespace soniclite
