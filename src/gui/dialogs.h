#pragma once

#include "database/history_repository.h"
#include "ffmpeg/ffmpeg_runner.h"
#include "settings/settings.h"

#include <windows.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace soniclite::gui {

// Opens Windows modern multi-select file dialog for audio & video files
std::vector<std::filesystem::path> ShowOpenMediaFilesDialog(HWND owner,
                                                            const std::filesystem::path& initial_dir = {});

// Opens Windows modern folder picker dialog
std::optional<std::filesystem::path> ShowSelectFolderDialog(HWND owner,
                                                            const std::filesystem::path& initial_dir = {});

// Read UTF-16 text from Windows clipboard (empty if unavailable)
std::wstring ReadClipboardText(HWND owner);

// Open a folder safely in Windows Explorer
bool OpenFolderInExplorer(HWND owner, const std::filesystem::path& folder);

// Native modal Preferences dialog (edits AppSettings; returns true if user clicked Save)
bool ShowPreferencesDialog(HWND owner, HINSTANCE instance, AppSettings& settings);

// Native modal Conversion History dialog (search, filter, open folder, delete record, reconvert).
// If user chooses "Reconvert with Saved Settings", returns that HistoryRecord.
std::optional<HistoryRecord> ShowHistoryDialog(HWND owner, HINSTANCE instance, HistoryRepository& repo);

// Native Diagnostics dialog showing architecture, FFmpeg version, license, encoders, DB & log paths
void ShowDiagnosticsDialog(HWND owner,
                           const FfmpegDiagnostics& diag,
                           bool db_open,
                           const std::filesystem::path& db_path,
                           const std::filesystem::path& log_path);

// Show About and Quick User Guide dialogs
void ShowAboutDialog(HWND owner, const std::wstring& extra_diagnostics = {});
void ShowQuickHelpDialog(HWND owner);

} // namespace soniclite::gui
