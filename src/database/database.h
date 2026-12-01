#pragma once

#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>

struct sqlite3;
struct sqlite3_stmt;

namespace soniclite {

// RAII wrapper for a prepared SQLite statement with type-safe parameter binding.
class SqlStatement {
public:
    SqlStatement() = default;
    SqlStatement(sqlite3* db, std::string_view sql);
    ~SqlStatement();

    SqlStatement(const SqlStatement&) = delete;
    SqlStatement& operator=(const SqlStatement&) = delete;
    SqlStatement(SqlStatement&& other) noexcept;
    SqlStatement& operator=(SqlStatement&& other) noexcept;

    bool Valid() const noexcept { return stmt_ != nullptr; }

    bool BindInt(int index, int value);
    bool BindInt64(int index, std::int64_t value);
    bool BindDouble(int index, double value);
    bool BindText(int index, std::string_view utf8);
    bool BindWideText(int index, std::wstring_view wide);

    // Returns SQLITE_ROW, SQLITE_DONE, or an error code
    int Step();
    void Reset();

    int ColumnInt(int col) const;
    std::int64_t ColumnInt64(int col) const;
    double ColumnDouble(int col) const;
    std::string ColumnText(int col) const;
    std::wstring ColumnWideText(int col) const;

private:
    sqlite3_stmt* stmt_ = nullptr;
};

class Database {
public:
    static constexpr int kCurrentSchemaVersion = 1;

    Database() = default;
    ~Database();

    Database(const Database&) = delete;
    Database& operator=(const Database&) = delete;

    // Open or create the SQLite database file and run schema migrations safely.
    bool Open(const std::filesystem::path& db_path, std::wstring* out_error = nullptr);
    void Close();

    bool IsOpen() const noexcept;
    int GetSchemaVersion();
    std::int64_t LastInsertRowId();
    std::wstring LastErrorMessage() const;

    // Acquire lock for thread-safe DB operations
    std::unique_lock<std::mutex> Lock() const { return std::unique_lock<std::mutex>(mutex_); }

    // Must be called while holding Lock()
    sqlite3* RawHandle() noexcept { return db_; }
    bool ExecuteSimple(std::string_view sql);

private:
    bool RunMigrations(std::wstring* out_error);
    bool MigrateToV1();

    mutable std::mutex mutex_;
    sqlite3* db_ = nullptr;
};

} // namespace soniclite
