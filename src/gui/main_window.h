#pragma once

#include "core/conversion_service.h"
#include "database/database.h"
#include "database/history_repository.h"
#include "ffmpeg/ffmpeg_runner.h"
#include "settings/settings.h"
#include "tasks/worker_pool.h"

#include <windows.h>
#include <shellapi.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace soniclite {

class MainWindow {
public:
    explicit MainWindow(HINSTANCE instance);
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    bool Create(int show_cmd);
    HWND GetHandle() const noexcept { return hwnd_; }

private:
    static constexpr UINT kMsgTaskUpdate = WM_APP + 101;
    static constexpr UINT kMsgDiagReady = WM_APP + 102;

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    LRESULT HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam);

    void OnCreate();
    void OnClose();
    void OnDestroy();
    void OnSize(int width, int height);
    void OnDpiChanged(UINT new_dpi, const RECT* suggested_rect);
    void OnCommand(WORD id, WORD notify_code, HWND control);
    void OnDropFiles(HDROP hdrop);
    void OnTaskUpdate(std::unique_ptr<ProgressUpdate> update);
    void OnDiagnosticsReady(std::unique_ptr<FfmpegDiagnostics> diag);

    void InitializeBackend();
    void ShutdownBackend();
    void CleanupTempDirectory() const;

    HMENU BuildMainMenu();
    void CreateChildControls();
    void PopulateInitialControlValues();
    void ApplyProfileToControls(const ConversionProfile& profile);
    void LayoutControls(int width, int height);
    void UpdateUiFont();
    void ApplyFontToAllChildren();
    int Scale(int logical_px) const noexcept;

    // UI action handlers
    void OnPasteUrl();
    void OnBrowseFiles();
    void OnValidateSource();
    void OnBrowseOutputFolder();
    void OnOpenOutputFolder();
    void OnFormatChanged();
    void OnPresetChanged();
    void OnManualProfileControlChanged();
    void OnStartConversion();
    void OnCancelTask();
    void OnRetryTask();
    void OnRemoveTask();
    void OnClearFinishedTasks();
    void OnShowHistory();
    void OnShowPreferences();
    void OnShowDiagnostics();

    void SyncFormatSpecificControls();
    ConversionProfile ReadProfileFromControls() const;
    void SetStatusText(const std::wstring& status, const std::wstring& error = {});
    void SetSelectedInputSummary(const std::wstring& summary);
    void PersistCurrentPreferences();
    void RecordCompletedTaskInHistory(const ProgressUpdate& update);

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    HFONT ui_font_ = nullptr;
    UINT dpi_ = 96;
    bool updating_controls_ = false;
    std::atomic<bool> shutting_down_{false};
    bool backend_stopped_ = false;

    // Backend services
    Database db_;
    std::unique_ptr<HistoryRepository> history_repo_;
    std::unique_ptr<SettingsStore> settings_store_;
    AppSettings settings_;
    FfmpegDiagnostics diagnostics_;
    bool diagnostics_loaded_ = false;
    std::thread diag_thread_;
    std::unique_ptr<WorkerManager> worker_manager_;

    // Track queued task metadata on UI thread
    struct UiTaskMeta {
        std::wstring source_input;
        SourceKind source_kind = SourceKind::LocalFile;
        ConversionProfile profile;
        std::int64_t created_epoch = 0;
        TaskState last_state = TaskState::Waiting;
    };
    std::unordered_map<std::uint64_t, UiTaskMeta> ui_tasks_;

    // Input section controls
    HWND grp_input_ = nullptr;
    HWND lbl_source_ = nullptr;
    HWND edit_url_ = nullptr;
    HWND btn_paste_ = nullptr;
    HWND btn_browse_file_ = nullptr;
    HWND btn_validate_ = nullptr;
    HWND lbl_selected_input_ = nullptr;

    // Output section controls
    HWND grp_output_ = nullptr;
    HWND lbl_format_ = nullptr;
    HWND combo_format_ = nullptr;
    HWND lbl_preset_ = nullptr;
    HWND combo_preset_ = nullptr;
    HWND lbl_bitrate_ = nullptr;
    HWND combo_bitrate_ = nullptr;
    HWND lbl_quality_ = nullptr;
    HWND combo_quality_ = nullptr;
    HWND lbl_samplerate_ = nullptr;
    HWND combo_samplerate_ = nullptr;
    HWND lbl_channels_ = nullptr;
    HWND combo_channels_ = nullptr;
    HWND lbl_output_dir_ = nullptr;
    HWND edit_output_dir_ = nullptr;
    HWND btn_browse_folder_ = nullptr;

    // Action buttons
    HWND btn_start_ = nullptr;
    HWND btn_cancel_ = nullptr;
    HWND btn_retry_ = nullptr;
    HWND btn_remove_ = nullptr;
    HWND btn_open_output_ = nullptr;

    // Progress controls
    HWND progress_bar_ = nullptr;
    HWND lbl_status_ = nullptr;
    HWND lbl_current_file_ = nullptr;
    HWND lbl_elapsed_ = nullptr;
    HWND lbl_error_ = nullptr;

    // Queue list view
    HWND list_queue_ = nullptr;

    // Selection state
    std::vector<std::filesystem::path> selected_files_;
    ConversionProfile active_profile_{};
    std::filesystem::path last_input_dir_;
};

} // namespace soniclite
