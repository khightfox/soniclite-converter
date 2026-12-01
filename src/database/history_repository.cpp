#include "database/history_repository.h"

#include "utilities/path_utils.h"

#include <sqlite3.h>

#include <algorithm>

namespace soniclite {

namespace {

std::wstring EscapeSqlLike(std::wstring_view raw) {
    std::wstring out;
    out.reserve(raw.size() + 8);
    for (wchar_t ch : raw) {
        if (ch == L'%' || ch == L'_' || ch == L'\\') {
            out.push_back(L'\\');
        }
        out.push_back(ch);
    }
    return out;
}

HistoryRecord ReadRecordRow(const SqlStatement& stmt) {
    HistoryRecord r{};
    r.id = stmt.ColumnInt64(0);
    r.task_id = static_cast<std::uint64_t>(stmt.ColumnInt64(1));
    r.input_filename = stmt.ColumnWideText(2);
    r.source_type = stmt.ColumnWideText(3);
    r.output_filename = stmt.ColumnWideText(4);
    r.output_format = stmt.ColumnWideText(5);
    r.profile_summary = stmt.ColumnWideText(6);
    r.bitrate_kbps = stmt.ColumnInt(7);
    r.vorbis_quality = stmt.ColumnInt(8);
    r.wav_depth = stmt.ColumnInt(9);
    r.sample_rate = stmt.ColumnInt(10);
    r.channels = stmt.ColumnInt(11);
    r.duration_seconds = stmt.ColumnDouble(12);
    r.output_size_bytes = static_cast<std::uint64_t>(std::max<std::int64_t>(0, stmt.ColumnInt64(13)));
    r.created_timestamp = stmt.ColumnInt64(14);
    r.completed_timestamp = stmt.ColumnInt64(15);
    r.task_status = stmt.ColumnWideText(16);
    r.error_summary = stmt.ColumnWideText(17);
    return r;
}

} // namespace

ConversionProfile HistoryRecord::ToConversionProfile() const noexcept {
    ConversionProfile p{};
    p.format = OutputFormatFromShortCode(output_format);
    p.preset = QualityPreset::Custom;
    p.bitrate_kbps = bitrate_kbps;
    p.vorbis_quality = vorbis_quality;
    p.wav_depth = (wav_depth >= 0 && wav_depth <= 2) ? static_cast<WavBitDepth>(wav_depth) : WavBitDepth::Pcm16;
    p.sample_rate_hz = sample_rate;
    p.channels = (channels >= 0 && channels <= 2) ? static_cast<ChannelMode>(channels) : ChannelMode::PreserveOriginal;
    return p;
}

HistoryRepository::HistoryRepository(Database& db) : db_(db) {}

std::int64_t HistoryRepository::Insert(const HistoryRecord& record) {
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return 0;
    }

    static constexpr std::string_view kSql =
        "INSERT INTO conversion_history ("
        "task_id, input_filename, source_type, output_filename, output_format, "
        "profile_summary, bitrate_kbps, vorbis_quality, wav_depth, sample_rate, "
        "channels, duration_seconds, output_size_bytes, created_timestamp, "
        "completed_timestamp, task_status, error_summary"
        ") VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);";

    SqlStatement stmt(db_.RawHandle(), kSql);
    if (!stmt.Valid()) {
        return 0;
    }

    stmt.BindInt64(1, static_cast<std::int64_t>(record.task_id));
    stmt.BindWideText(2, record.input_filename);
    stmt.BindWideText(3, record.source_type);
    stmt.BindWideText(4, record.output_filename);
    stmt.BindWideText(5, record.output_format);
    stmt.BindWideText(6, record.profile_summary);
    stmt.BindInt(7, record.bitrate_kbps);
    stmt.BindInt(8, record.vorbis_quality);
    stmt.BindInt(9, record.wav_depth);
    stmt.BindInt(10, record.sample_rate);
    stmt.BindInt(11, record.channels);
    stmt.BindDouble(12, record.duration_seconds);
    stmt.BindInt64(13, static_cast<std::int64_t>(record.output_size_bytes));
    stmt.BindInt64(14, record.created_timestamp);
    stmt.BindInt64(15, record.completed_timestamp);
    stmt.BindWideText(16, record.task_status);
    stmt.BindWideText(17, record.error_summary);

    if (stmt.Step() != SQLITE_DONE) {
        return 0;
    }
    return static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_.RawHandle()));
}

std::vector<HistoryRecord> HistoryRepository::Query(const HistoryFilter& filter) const {
    std::vector<HistoryRecord> results;
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return results;
    }

    const bool has_search = !TrimWhitespace(filter.search_text).empty();
    const bool has_format = !filter.format_filter.empty() && filter.format_filter != L"All";
    const bool has_status = !filter.status_filter.empty() && filter.status_filter != L"All";

    std::string sql =
        "SELECT id, task_id, input_filename, source_type, output_filename, output_format, "
        "profile_summary, bitrate_kbps, vorbis_quality, wav_depth, sample_rate, channels, "
        "duration_seconds, output_size_bytes, created_timestamp, completed_timestamp, "
        "task_status, error_summary "
        "FROM conversion_history WHERE 1=1";

    if (has_search) {
        sql += " AND (input_filename LIKE ? ESCAPE '\\' OR output_filename LIKE ? ESCAPE '\\' OR error_summary LIKE ? ESCAPE '\\')";
    }
    if (has_format) {
        sql += " AND output_format = ?";
    }
    if (has_status) {
        sql += " AND task_status = ?";
    }
    sql += " ORDER BY completed_timestamp DESC, id DESC LIMIT ?;";

    SqlStatement stmt(db_.RawHandle(), sql);
    if (!stmt.Valid()) {
        return results;
    }

    int idx = 1;
    if (has_search) {
        const std::wstring pattern = L"%" + EscapeSqlLike(TrimWhitespace(filter.search_text)) + L"%";
        stmt.BindWideText(idx++, pattern);
        stmt.BindWideText(idx++, pattern);
        stmt.BindWideText(idx++, pattern);
    }
    if (has_format) {
        stmt.BindWideText(idx++, filter.format_filter);
    }
    if (has_status) {
        stmt.BindWideText(idx++, filter.status_filter);
    }
    stmt.BindInt(idx, std::clamp(filter.limit, 1, 5000));

    while (stmt.Step() == SQLITE_ROW) {
        results.push_back(ReadRecordRow(stmt));
    }
    return results;
}

std::optional<HistoryRecord> HistoryRepository::GetById(std::int64_t id) const {
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return std::nullopt;
    }

    static constexpr std::string_view kSql =
        "SELECT id, task_id, input_filename, source_type, output_filename, output_format, "
        "profile_summary, bitrate_kbps, vorbis_quality, wav_depth, sample_rate, channels, "
        "duration_seconds, output_size_bytes, created_timestamp, completed_timestamp, "
        "task_status, error_summary "
        "FROM conversion_history WHERE id = ?;";

    SqlStatement stmt(db_.RawHandle(), kSql);
    if (!stmt.Valid()) {
        return std::nullopt;
    }
    stmt.BindInt64(1, id);
    if (stmt.Step() == SQLITE_ROW) {
        return ReadRecordRow(stmt);
    }
    return std::nullopt;
}

bool HistoryRepository::DeleteById(std::int64_t id) {
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return false;
    }
    SqlStatement stmt(db_.RawHandle(), "DELETE FROM conversion_history WHERE id = ?;");
    if (!stmt.Valid()) {
        return false;
    }
    stmt.BindInt64(1, id);
    return stmt.Step() == SQLITE_DONE;
}

bool HistoryRepository::DeleteAll() {
    auto lock = db_.Lock();
    if (db_.RawHandle() == nullptr) {
        return false;
    }
    return db_.ExecuteSimple("DELETE FROM conversion_history;");
}

} // namespace soniclite
