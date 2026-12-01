#pragma once

#include "core/conversion_service.h"
#include "database/database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace soniclite {

struct HistoryRecord {
    std::int64_t id = 0;
    std::uint64_t task_id = 0;
    std::wstring input_filename;
    std::wstring source_type;
    std::wstring output_filename;
    std::wstring output_format;     // MP3, WAV, OGG, M4A
    std::wstring profile_summary;
    int bitrate_kbps = 192;
    int vorbis_quality = 5;
    int wav_depth = 0;
    int sample_rate = 44100;
    int channels = 0;
    double duration_seconds = 0.0;
    std::uint64_t output_size_bytes = 0;
    std::int64_t created_timestamp = 0;
    std::int64_t completed_timestamp = 0;
    std::wstring task_status;       // Completed, Failed, Cancelled
    std::wstring error_summary;

    ConversionProfile ToConversionProfile() const noexcept;
};

struct HistoryFilter {
    std::wstring search_text;       // Matches input_filename, output_filename, or error_summary
    std::wstring format_filter;     // Empty or "All", or "MP3"/"WAV"/"OGG"/"M4A"
    std::wstring status_filter;     // Empty or "All", or "Completed"/"Failed"/"Cancelled"
    int limit = 500;
};

class HistoryRepository {
public:
    explicit HistoryRepository(Database& db);

    // Insert a history record using prepared statements; returns row id or 0 on failure
    std::int64_t Insert(const HistoryRecord& record);

    // Search & filter history records (newest first) using bound parameters
    std::vector<HistoryRecord> Query(const HistoryFilter& filter = {}) const;

    // Retrieve a single history record by database ID
    std::optional<HistoryRecord> GetById(std::int64_t id) const;

    // Delete a single history record ONLY — never deletes any media file on disk
    bool DeleteById(std::int64_t id);

    // Delete all history records ONLY — never deletes media files on disk
    bool DeleteAll();

private:
    Database& db_;
};

} // namespace soniclite
