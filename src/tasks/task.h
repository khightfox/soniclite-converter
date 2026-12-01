#pragma once

#include "core/conversion_service.h"
#include "core/media_info.h"
#include "core/source_validator.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace soniclite {

enum class TaskState {
    Waiting = 0,
    Validating = 1,
    Downloading = 2,
    Converting = 3,
    Completed = 4,
    Failed = 5,
    Cancelled = 6
};

inline std::wstring_view TaskStateToDisplayName(TaskState state) noexcept {
    switch (state) {
        case TaskState::Waiting:     return L"Waiting";
        case TaskState::Validating:  return L"Validating";
        case TaskState::Downloading: return L"Downloading";
        case TaskState::Converting:  return L"Converting";
        case TaskState::Completed:   return L"Completed";
        case TaskState::Failed:      return L"Failed";
        case TaskState::Cancelled:   return L"Cancelled";
    }
    return L"Waiting";
}

inline bool IsTerminalTaskState(TaskState state) noexcept {
    return state == TaskState::Completed ||
           state == TaskState::Failed ||
           state == TaskState::Cancelled;
}

struct ConversionTask {
    std::uint64_t id = 0;
    std::wstring source_input;
    SourceKind source_kind = SourceKind::LocalFile;
    std::wstring display_name;
    std::filesystem::path output_dir;
    std::wstring output_stem;
    ConversionProfile profile;
    bool overwrite_existing = false;
    bool auto_rename_if_exists = false;
    std::filesystem::path temp_dir;
    std::filesystem::path custom_ffmpeg_dir;

    TaskState state = TaskState::Waiting;
    double progress_percent = 0.0;
    std::filesystem::path output_path;
    std::uint64_t output_size_bytes = 0;
    double duration_seconds = 0.0;
    std::wstring error_message;
    std::string technical_details;
    std::int64_t created_epoch_sec = 0;
    std::int64_t completed_epoch_sec = 0;

    std::shared_ptr<std::atomic<bool>> cancel_flag = std::make_shared<std::atomic<bool>>(false);
};

struct ProgressUpdate {
    std::uint64_t task_id = 0;
    TaskState state = TaskState::Waiting;
    double progress_percent = 0.0;
    double elapsed_seconds = 0.0;
    std::wstring display_name;
    std::wstring profile_summary;
    std::wstring output_path;
    std::wstring speed_text;
    std::wstring error_message;
    std::string technical_details;
    std::uint64_t output_size_bytes = 0;
    double duration_seconds = 0.0;
    bool is_final_record = false;
};

} // namespace soniclite
