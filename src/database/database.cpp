#include "database/database.h"

#include "utilities/path_utils.h"

#include <sqlite3.h>

#include <system_error>

namespace soniclite {

// ---------------------- SqlStatement ----------------------

SqlStatement::SqlStatement(sqlite3* db, std::string_view sql) {
    if (db != nullptr) {
        sqlite3_prepare_v2(db, sql.data(), static_cast<int>(sql.size()), &stmt_, nullptr);
    }
}

SqlStatement::~SqlStatement() {
    if (stmt_ != nullptr) {
        sqlite3_finalize(stmt_);
        stmt_ = nullptr;
    }
}

SqlStatement::SqlStatement(SqlStatement&& other) noexcept : stmt_(other.stmt_) {
    other.stmt_ = nullptr;
}

SqlStatement& SqlStatement::operator=(SqlStatement&& other) noexcept {
    if (this != &other) {
        if (stmt_ != nullptr) {
            sqlite3_finalize(stmt_);
        }
        stmt_ = other.stmt_;
        other.stmt_ = nullptr;
    }
    return *this;
}

bool SqlStatement::BindInt(int index, int value) {
    return stmt_ != nullptr && sqlite3_bind_int(stmt_, index, value) == SQLITE_OK;
}

bool SqlStatement::BindInt64(int index, std::int64_t value) {
    return stmt_ != nullptr && sqlite3_bind_int64(stmt_, index, value) == SQLITE_OK;
}

bool SqlStatement::BindDouble(int index, double value) {
    return stmt_ != nullptr && sqlite3_bind_double(stmt_, index, value) == SQLITE_OK;
}

bool SqlStatement::BindText(int index, std::string_view utf8) {
    return stmt_ != nullptr &&
           sqlite3_bind_text(stmt_, index, utf8.data(), static_cast<int>(utf8.size()), SQLITE_TRANSIENT) == SQLITE_OK;
}

bool SqlStatement::BindWideText(int index, std::wstring_view wide) {
    const std::string utf8 = WideToUtf8(wide);
    return BindText(index, utf8);
}

int SqlStatement::Step() {
    return stmt_ != nullptr ? sqlite3_step(stmt_) : SQLITE_MISUSE;
}

void SqlStatement::Reset() {
    if (stmt_ != nullptr) {
        sqlite3_reset(stmt_);
        sqlite3_clear_bindings(stmt_);
    }
}

int SqlStatement::ColumnInt(int col) const {
    return stmt_ != nullptr ? sqlite3_column_int(stmt_, col) : 0;
}

std::int64_t SqlStatement::ColumnInt64(int col) const {
    return stmt_ != nullptr ? static_cast<std::int64_t>(sqlite3_column_int64(stmt_, col)) : 0;
}

double SqlStatement::ColumnDouble(int col) const {
    return stmt_ != nullptr ? sqlite3_column_double(stmt_, col) : 0.0;
}

std::string SqlStatement::ColumnText(int col) const {
    if (stmt_ == nullptr) return {};
    const unsigned char* ptr = sqlite3_column_text(stmt_, col);
    if (ptr == nullptr) return {};
    const int bytes = sqlite3_column_bytes(stmt_, col);
    return std::string(reinterpret_cast<const char*>(ptr), static_cast<size_t>(bytes));
}

std::wstring SqlStatement::ColumnWideText(int col) const {
    return Utf8ToWide(ColumnText(col));
}

// ---------------------- Database ----------------------

Database::~Database() {
    Close();
}

bool Database::Open(const std::filesystem::path& db_path, std::wstring* out_error) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }

    if (db_path.empty()) {
        if (out_error) *out_error = L"Database path is empty.";
        return false;
    }

    std::error_code ec;
    const auto parent = db_path.parent_path();
    if (!parent.empty() && !std::filesystem::exists(parent, ec)) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            if (out_error) *out_error = L"Unable to create database directory.";
            return false;
        }
    }

    const std::string utf8_path = WideToUtf8(db_path.wstring());
    const int rc = sqlite3_open_v2(
        utf8_path.c_str(),
        &db_,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
        nullptr);
    if (rc != SQLITE_OK || db_ == nullptr) {
        if (out_error) {
            *out_error = db_ != nullptr ? Utf8ToWide(sqlite3_errmsg(db_)) : L"Failed to open SQLite database.";
        }
        if (db_ != nullptr) {
            sqlite3_close(db_);
            db_ = nullptr;
        }
        return false;
    }

    sqlite3_busy_timeout(db_, 5000);
    ExecuteSimple("PRAGMA journal_mode=WAL;");
    ExecuteSimple("PRAGMA synchronous=NORMAL;");
    ExecuteSimple("PRAGMA foreign_keys=ON;");

    if (!RunMigrations(out_error)) {
        sqlite3_close(db_);
        db_ = nullptr;
        return false;
    }
    return true;
}

void Database::Close() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_ != nullptr) {
        sqlite3_close(db_);
        db_ = nullptr;
    }
}

bool Database::IsOpen() const noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    return db_ != nullptr;
}

int Database::GetSchemaVersion() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (db_ == nullptr) return 0;
    SqlStatement stmt(db_, "PRAGMA user_version;");
    if (stmt.Valid() && stmt.Step() == SQLITE_ROW) {
        return stmt.ColumnInt(0);
    }
    return 0;
}

std::int64_t Database::LastInsertRowId() {
    std::lock_guard<std::mutex> lock(mutex_);
    return db_ != nullptr ? static_cast<std::int64_t>(sqlite3_last_insert_rowid(db_)) : 0;
}

std::wstring Database::LastErrorMessage() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return db_ != nullptr ? Utf8ToWide(sqlite3_errmsg(db_)) : L"Database not open.";
}

bool Database::ExecuteSimple(std::string_view sql) {
    if (db_ == nullptr) return false;
    std::string owned(sql);
    return sqlite3_exec(db_, owned.c_str(), nullptr, nullptr, nullptr) == SQLITE_OK;
}

bool Database::RunMigrations(std::wstring* out_error) {
    int version = 0;
    {
        SqlStatement stmt(db_, "PRAGMA user_version;");
        if (stmt.Valid() && stmt.Step() == SQLITE_ROW) {
            version = stmt.ColumnInt(0);
        }
    }

    if (version > kCurrentSchemaVersion) {
        if (out_error) {
            *out_error = L"Database schema version is newer than supported by this version of SonicLite.";
        }
        return false;
    }

    if (version < 1) {
        if (!MigrateToV1()) {
            if (out_error) {
                *out_error = Utf8ToWide(sqlite3_errmsg(db_));
            }
            return false;
        }
    }

    return true;
}

bool Database::MigrateToV1() {
    if (!ExecuteSimple("BEGIN IMMEDIATE TRANSACTION;")) {
        return false;
    }

    static constexpr const char* kSchemaV1 = R"SQL(
        CREATE TABLE IF NOT EXISTS conversion_history (
            id                  INTEGER PRIMARY KEY AUTOINCREMENT,
            task_id             INTEGER NOT NULL,
            input_filename      TEXT    NOT NULL,
            source_type         TEXT    NOT NULL,
            output_filename     TEXT    NOT NULL,
            output_format       TEXT    NOT NULL,
            profile_summary     TEXT    NOT NULL,
            bitrate_kbps        INTEGER NOT NULL DEFAULT 192,
            vorbis_quality      INTEGER NOT NULL DEFAULT 5,
            wav_depth           INTEGER NOT NULL DEFAULT 0,
            sample_rate         INTEGER NOT NULL DEFAULT 44100,
            channels            INTEGER NOT NULL DEFAULT 0,
            duration_seconds    REAL    NOT NULL DEFAULT 0.0,
            output_size_bytes   INTEGER NOT NULL DEFAULT 0,
            created_timestamp   INTEGER NOT NULL DEFAULT 0,
            completed_timestamp INTEGER NOT NULL DEFAULT 0,
            task_status         TEXT    NOT NULL,
            error_summary       TEXT    NOT NULL DEFAULT ''
        );

        CREATE INDEX IF NOT EXISTS idx_history_completed ON conversion_history(completed_timestamp DESC);
        CREATE INDEX IF NOT EXISTS idx_history_format    ON conversion_history(output_format);
        CREATE INDEX IF NOT EXISTS idx_history_status    ON conversion_history(task_status);

        CREATE TABLE IF NOT EXISTS app_settings (
            setting_key   TEXT PRIMARY KEY,
            setting_value TEXT NOT NULL
        );

        PRAGMA user_version = 1;
    )SQL";

    if (!ExecuteSimple(kSchemaV1)) {
        ExecuteSimple("ROLLBACK;");
        return false;
    }
    return ExecuteSimple("COMMIT;");
}

} // namespace soniclite
