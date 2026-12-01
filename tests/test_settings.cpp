#include "database/database.h"
#include "database/history_repository.h"
#include "settings/settings.h"
#include "utilities/logger.h"
#include "utilities/path_utils.h"

#include <filesystem>
#include <fstream>
#include <iostream>

using namespace soniclite;

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
    if (!cond) {
        std::cerr << "[FAIL] " << msg << "\n";
        ++g_failures;
    }
}

void TestDatabaseAndSettings() {
    const auto temp_dir = CreateUniqueTempFilePath(std::filesystem::temp_directory_path(), L"soniclite_db_", L"");
    std::filesystem::create_directories(temp_dir);
    const auto db_path = temp_dir / L"test.db";

    // Failure test: opening a directory path as DB fails gracefully
    {
        Database bad_db;
        std::wstring err;
        Check(!bad_db.Open(temp_dir, &err), "Opening directory as SQLite DB fails cleanly");
        Check(!bad_db.IsOpen(), "Unavailable DB reports IsOpen == false");
    }

    // Open & verify schema migration
    {
        Database db;
        std::wstring err;
        Check(db.Open(db_path, &err), "Open new SQLite database succeeds");
        Check(db.GetSchemaVersion() == Database::kCurrentSchemaVersion, "Schema migrated to version 1");

        SettingsStore store(db);
        AppSettings s = AppSettings::MakeDefaults();
        s.default_output_dir = temp_dir / L"CustomOut";
        s.confirm_before_overwrite = false;
        s.default_profile.format = OutputFormat::Ogg;
        s.default_profile.vorbis_quality = 8;
        s.default_profile.sample_rate_hz = 48000;
        s.default_profile.channels = ChannelMode::Stereo;
        s.max_worker_count = 3;
        s.max_concurrent_ffmpeg = 2;
        s.max_download_mb = 512;
        Check(store.Save(s), "Settings saved successfully");
    }

    // Reopen database & verify persistence
    {
        Database db;
        Check(db.Open(db_path), "Reopen existing SQLite database succeeds");
        SettingsStore store(db);
        const AppSettings loaded = store.Load();
        Check(loaded.default_output_dir == temp_dir / L"CustomOut", "Output dir persisted");
        Check(!loaded.confirm_before_overwrite, "Overwrite flag persisted");
        Check(loaded.default_profile.format == OutputFormat::Ogg, "Default format persisted");
        Check(loaded.default_profile.vorbis_quality == 8, "Vorbis quality persisted");
        Check(loaded.default_profile.sample_rate_hz == 48000, "Sample rate persisted");
        Check(loaded.default_profile.channels == ChannelMode::Stereo, "Channel mode persisted");
        Check(loaded.max_worker_count == 3, "Worker count persisted");
        Check(loaded.max_concurrent_ffmpeg == 2, "Max concurrent FFmpeg persisted");
        Check(loaded.max_download_mb == 512, "Max download MB persisted");

        // Test History Repository CRUD, search, filters, SQL injection resilience, and file safety
        HistoryRepository repo(db);

        const auto original_media = temp_dir / L"my_original_song.wav";
        {
            std::ofstream ofs(original_media, std::ios::binary);
            ofs << "DUMMY";
        }

        HistoryRecord r1{};
        r1.task_id = 101;
        r1.input_filename = original_media.wstring();
        r1.source_type = L"Local File";
        r1.output_filename = (temp_dir / L"my_original_song.mp3").wstring();
        r1.output_format = L"MP3";
        r1.profile_summary = L"MP3 192 kbps | 44100 Hz";
        r1.bitrate_kbps = 192;
        r1.sample_rate = 44100;
        r1.channels = 2;
        r1.duration_seconds = 42.5;
        r1.output_size_bytes = 1024000;
        r1.created_timestamp = 1700000000;
        r1.completed_timestamp = 1700000010;
        r1.task_status = L"Completed";
        const auto id1 = repo.Insert(r1);
        Check(id1 > 0, "Inserted history record 1");

        HistoryRecord r2{};
        r2.task_id = 102;
        r2.input_filename = L"C:\\audio\\interview.mkv";
        r2.source_type = L"Local File";
        r2.output_filename = L"";
        r2.output_format = L"WAV";
        r2.profile_summary = L"WAV 24-bit PCM | 48000 Hz";
        r2.wav_depth = 1;
        r2.sample_rate = 48000;
        r2.channels = 1;
        r2.created_timestamp = 1700000100;
        r2.completed_timestamp = 1700000105;
        r2.task_status = L"Failed";
        r2.error_summary = L"No audio stream found.";
        const auto id2 = repo.Insert(r2);
        Check(id2 > 0, "Inserted history record 2");

        // All records query
        Check(repo.Query().size() == 2, "Query returns both records");

        // Filter by format
        HistoryFilter f_mp3;
        f_mp3.format_filter = L"MP3";
        const auto mp3_rows = repo.Query(f_mp3);
        Check(mp3_rows.size() == 1 && mp3_rows[0].id == id1, "Filter by format MP3 works");

        // Filter by status
        HistoryFilter f_fail;
        f_fail.status_filter = L"Failed";
        const auto fail_rows = repo.Query(f_fail);
        Check(fail_rows.size() == 1 && fail_rows[0].id == id2, "Filter by status Failed works");

        // Search text
        HistoryFilter f_search;
        f_search.search_text = L"interview";
        const auto search_rows = repo.Query(f_search);
        Check(search_rows.size() == 1 && search_rows[0].id == id2, "Search by filename works");

        // SQL injection attempt via search parameter must return 0 matches and leave table intact
        HistoryFilter f_sqli;
        f_sqli.search_text = L"' OR 1=1; DROP TABLE conversion_history; --";
        Check(repo.Query(f_sqli).empty(), "Prepared statement neutralizes SQL injection search");
        Check(repo.Query().size() == 2, "Table intact after SQL injection probe");

        // Reconvert profile round-trip
        const auto fetched = repo.GetById(id2);
        Check(fetched.has_value(), "GetById finds record 2");
        if (fetched.has_value()) {
            const auto prof = fetched->ToConversionProfile();
            Check(prof.format == OutputFormat::Wav && prof.wav_depth == WavBitDepth::Pcm24 &&
                  prof.sample_rate_hz == 48000 && prof.channels == ChannelMode::Mono,
                  "Saved history profile reconstructs accurately for reconversion");
        }

        // Delete history record MUST NOT delete original media file on disk
        Check(repo.DeleteById(id1), "DeleteById removes DB record");
        Check(repo.Query().size() == 1, "DB now has 1 record");
        Check(std::filesystem::exists(original_media), "Deleting history record did NOT delete original file");
    }

    // Logger redaction & rotation test
    {
        Check(Logger::RedactSensitiveText("https://alice:topsecret@example.com/a.mp3") ==
              "https://***@example.com/a.mp3",
              "Logger redacts URL credentials");

        const auto log_file = temp_dir / L"soniclite.log";
        Logger::Instance().Initialize(log_file, 4096);
        for (int i = 0; i < 120; ++i) {
            Logger::Instance().Info(L"Diagnostic log rotation entry number " + std::to_wstring(i) +
                                    L" with padding text to exceed four kilobytes cleanly.");
        }
        auto rotated = log_file;
        rotated += L".1";
        Check(std::filesystem::exists(log_file), "Active log file exists");
        Check(std::filesystem::exists(rotated), "Rotated log file (.1) created when size cap exceeded");
    }

    std::error_code ec;
    std::filesystem::remove_all(temp_dir, ec);
}

} // namespace

int main() {
    TestDatabaseAndSettings();

    if (g_failures == 0) {
        std::cout << "All SQLite database, history, settings, and logger tests passed.\n";
        return 0;
    }
    std::cerr << g_failures << " test(s) failed.\n";
    return 1;
}
