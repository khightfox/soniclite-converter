#include "gui/main_window.h"

#include "app/app_config.h"
#include "core/source_validator.h"
#include "ffmpeg/ffprobe_runner.h"
#include "gui/controls.h"
#include "gui/dialogs.h"
#include "network/url_policy.h"
#include "network/winhttp_client.h"
#include "resource.h"
#include "utilities/logger.h"
#include "utilities/path_utils.h"

#include <commctrl.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <sstream>
#include <system_error>

namespace soniclite {

namespace {

constexpr wchar_t kWindowClassName[] = L"SonicLiteConverterMainWindow";

UINT QueryWindowDpi(HWND hwnd) {
    if (hwnd != nullptr) {
        const UINT dpi = GetDpiForWindow(hwnd);
        if (dpi != 0) {
            return dpi;
        }
    }
    return 96;
}

std::int64_t NowEpochSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

} // namespace

MainWindow::MainWindow(HINSTANCE instance)
    : instance_(instance),
      settings_(AppSettings::MakeDefaults()) {
    active_profile_ = settings_.default_profile;
}

MainWindow::~MainWindow() {
    ShutdownBackend();
    if (ui_font_ != nullptr) {
        DeleteObject(ui_font_);
        ui_font_ = nullptr;
    }
}

bool MainWindow::Create(int show_cmd) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &MainWindow::WindowProc;
    wc.hInstance = instance_;
    wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = static_cast<HICON>(LoadImageW(instance_,
                                               MAKEINTRESOURCEW(IDI_APP_ICON),
                                               IMAGE_ICON,
                                               GetSystemMetrics(SM_CXSMICON),
                                               GetSystemMetrics(SM_CYSMICON),
                                               LR_DEFAULTCOLOR));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const auto& info = GetBuildInfo();
    std::wstring title(info.app_name);
    title += L" ";
    title += info.version;
    title += L" [";
    title += info.architecture;
    title += L"]";

    HMENU menu = BuildMainMenu();

    hwnd_ = CreateWindowExW(
        WS_EX_APPWINDOW | WS_EX_ACCEPTFILES,
        kWindowClassName,
        title.c_str(),
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        980,
        720,
        nullptr,
        menu,
        instance_,
        this);

    if (hwnd_ == nullptr) {
        if (menu != nullptr) {
            DestroyMenu(menu);
        }
        return false;
    }

    ShowWindow(hwnd_, show_cmd);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK MainWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    MainWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* create_struct = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        self = static_cast<MainWindow*>(create_struct->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(msg, wparam, lparam);
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

LRESULT MainWindow::HandleMessage(UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CREATE:
            OnCreate();
            return 0;

        case WM_SIZE:
            OnSize(LOWORD(lparam), HIWORD(lparam));
            return 0;

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lparam);
            mmi->ptMinTrackSize.x = Scale(820);
            mmi->ptMinTrackSize.y = Scale(600);
            return 0;
        }

        case WM_DPICHANGED:
            OnDpiChanged(HIWORD(wparam), reinterpret_cast<const RECT*>(lparam));
            return 0;

        case WM_COMMAND:
            OnCommand(LOWORD(wparam), HIWORD(wparam), reinterpret_cast<HWND>(lparam));
            return 0;

        case WM_DROPFILES:
            OnDropFiles(reinterpret_cast<HDROP>(wparam));
            return 0;

        case kMsgTaskUpdate: {
            std::unique_ptr<ProgressUpdate> upd(reinterpret_cast<ProgressUpdate*>(lparam));
            if (upd && !shutting_down_.load(std::memory_order_relaxed)) {
                OnTaskUpdate(std::move(upd));
            }
            return 0;
        }

        case kMsgDiagReady: {
            std::unique_ptr<FfmpegDiagnostics> diag(reinterpret_cast<FfmpegDiagnostics*>(lparam));
            if (diag && !shutting_down_.load(std::memory_order_relaxed)) {
                OnDiagnosticsReady(std::move(diag));
            }
            return 0;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            HWND ctrl = reinterpret_cast<HWND>(lparam);
            SetBkMode(hdc, TRANSPARENT);
            if (ctrl == lbl_error_) {
                SetTextColor(hdc, RGB(175, 25, 25));
            } else {
                SetTextColor(hdc, GetSysColor(COLOR_WINDOWTEXT));
            }
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }

        case WM_CLOSE:
            OnClose();
            return 0;

        case WM_DESTROY:
            OnDestroy();
            return 0;

        default:
            return DefWindowProcW(hwnd_, msg, wparam, lparam);
    }
}

void MainWindow::InitializeBackend() {
    // 1. Open per-user SQLite database and load persisted settings
    std::wstring db_err;
    if (db_.Open(GetDatabasePath(), &db_err)) {
        history_repo_ = std::make_unique<HistoryRepository>(db_);
        settings_store_ = std::make_unique<SettingsStore>(db_);
        settings_ = settings_store_->Load();
        Logger::Instance().Info(L"SQLite database ready at " + GetDatabasePath().wstring());
    } else {
        Logger::Instance().Warn(L"SQLite database unavailable (" + db_err + L"); using default settings.");
        settings_ = AppSettings::MakeDefaults();
    }

    if (settings_.remember_last_format) {
        active_profile_ = settings_.default_profile;
    } else {
        active_profile_ = ConversionProfile{};
        ApplyQualityPreset(active_profile_, QualityPreset::High);
    }
    if (settings_.remember_last_folder) {
        last_input_dir_ = settings_.last_input_folder;
    }

    // 2. Start multi-worker engine with bounded queue and WinHTTP authorized downloader
    worker_manager_ = std::make_unique<WorkerManager>(
        settings_.max_worker_count, settings_.max_concurrent_ffmpeg, 256);

    HWND target_hwnd = hwnd_;
    worker_manager_->SetUpdateCallback([this, target_hwnd](const ProgressUpdate& update) {
        if (shutting_down_.load(std::memory_order_relaxed) || target_hwnd == nullptr) {
            return;
        }
        auto* payload = new ProgressUpdate(update);
        if (!PostMessageW(target_hwnd, kMsgTaskUpdate, 0, reinterpret_cast<LPARAM>(payload))) {
            delete payload;
        }
    });

    const int max_dl_mb = settings_.max_download_mb;
    worker_manager_->SetDownloadHandler(
        [max_dl_mb](const std::wstring& url,
                    const std::filesystem::path& temp_dir,
                    std::atomic<bool>* cancel_flag,
                    const std::function<void(double)>& on_prog) -> DownloadResult {
            HttpDownloadConfig cfg{};
            cfg.max_download_bytes = static_cast<std::uint64_t>(max_dl_mb) * 1024ULL * 1024ULL;
            WinHttpClient client(cfg);
            return client.DownloadAuthorizedMedia(url, temp_dir, cancel_flag, on_prog);
        });

    worker_manager_->Start();

    // 3. Probe FFmpeg diagnostics asynchronously so startup remains instant
    diag_thread_ = std::thread([this, target_hwnd]() {
        FfmpegRunner runner;
        auto diag = std::make_unique<FfmpegDiagnostics>(runner.RunDiagnostics());
        if (shutting_down_.load(std::memory_order_relaxed)) {
            return;
        }
        auto* raw = diag.release();
        if (!PostMessageW(target_hwnd, kMsgDiagReady, 0, reinterpret_cast<LPARAM>(raw))) {
            delete raw;
        }
    });
}

void MainWindow::ShutdownBackend() {
    if (backend_stopped_) {
        return;
    }
    backend_stopped_ = true;
    shutting_down_.store(true, std::memory_order_relaxed);

    if (worker_manager_) {
        worker_manager_->SetUpdateCallback({});
        worker_manager_->Shutdown();
        worker_manager_.reset();
    }

    if (diag_thread_.joinable()) {
        diag_thread_.join();
    }

    PersistCurrentPreferences();
    if (settings_.cleanup_temp_files) {
        CleanupTempDirectory();
    }

    settings_store_.reset();
    history_repo_.reset();
    db_.Close();
}

void MainWindow::CleanupTempDirectory() const {
    if (settings_.temp_directory.empty()) return;
    std::error_code ec;
    if (!std::filesystem::is_directory(settings_.temp_directory, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(settings_.temp_directory, ec)) {
        const auto name = entry.path().filename().wstring();
        if (name.starts_with(L".soniclite_")) {
            std::filesystem::remove(entry.path(), ec);
        }
    }
}

HMENU MainWindow::BuildMainMenu() {
    HMENU root = CreateMenu();
    if (root == nullptr) {
        return nullptr;
    }

    HMENU file_menu = CreatePopupMenu();
    AppendMenuW(file_menu, MF_STRING, IDM_FILE_OPEN, L"&Open Media File(s)...");
    AppendMenuW(file_menu, MF_STRING, IDM_FILE_OUTPUT_FOLDER, L"Select &Output Folder...");
    AppendMenuW(file_menu, MF_STRING, IDM_FILE_OPEN_OUTPUT, L"Open Output &Folder");
    AppendMenuW(file_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(file_menu, MF_STRING, IDM_FILE_EXIT, L"E&xit\tAlt+F4");

    HMENU tools_menu = CreatePopupMenu();
    AppendMenuW(tools_menu, MF_STRING, IDM_TOOLS_HISTORY, L"Conversion &History...");
    AppendMenuW(tools_menu, MF_STRING, IDM_TOOLS_DIAGNOSTICS, L"FFmpeg &Diagnostics...");
    AppendMenuW(tools_menu, MF_STRING, IDM_TOOLS_OPEN_LOGS, L"Open &Logs Folder");
    AppendMenuW(tools_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(tools_menu, MF_STRING, IDM_TOOLS_CLEAR_FINISHED, L"&Clear Finished Tasks");

    HMENU settings_menu = CreatePopupMenu();
    AppendMenuW(settings_menu, MF_STRING, IDM_SETTINGS_PREFERENCES, L"&Preferences...");

    HMENU help_menu = CreatePopupMenu();
    AppendMenuW(help_menu, MF_STRING, IDM_HELP_USER_GUIDE, L"&Quick User Guide...");
    AppendMenuW(help_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(help_menu, MF_STRING, IDM_HELP_ABOUT, L"&About SonicLite Converter...");

    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(file_menu), L"&File");
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(tools_menu), L"&Tools");
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(settings_menu), L"&Settings");
    AppendMenuW(root, MF_POPUP, reinterpret_cast<UINT_PTR>(help_menu), L"&Help");
    return root;
}

void MainWindow::UpdateUiFont() {
    if (ui_font_ != nullptr) {
        DeleteObject(ui_font_);
        ui_font_ = nullptr;
    }

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi_)) {
        ui_font_ = CreateFontIndirectW(&ncm.lfMessageFont);
    }
    if (ui_font_ == nullptr) {
        ui_font_ = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    }
}

void MainWindow::ApplyFontToAllChildren() {
    EnumChildWindows(
        hwnd_,
        [](HWND child, LPARAM lp) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(lp), TRUE);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(ui_font_));
}

int MainWindow::Scale(int logical_px) const noexcept {
    return MulDiv(logical_px, static_cast<int>(dpi_), 96);
}

void MainWindow::OnCreate() {
    dpi_ = QueryWindowDpi(hwnd_);
    UpdateUiFont();
    InitializeBackend();
    CreateChildControls();
    PopulateInitialControlValues();

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    LayoutControls(rc.right - rc.left, rc.bottom - rc.top);
}

void MainWindow::OnClose() {
    if (worker_manager_ && worker_manager_->HasActiveTasks()) {
        const int ans = MessageBoxW(
            hwnd_,
            L"One or more conversion tasks are still active.\nCancel running tasks and exit SonicLite Converter?",
            L"Active Conversions Running",
            MB_YESNO | MB_ICONWARNING);
        if (ans != IDYES) {
            return;
        }
    }
    ShutdownBackend();
    DestroyWindow(hwnd_);
}

void MainWindow::OnDestroy() {
    ShutdownBackend();
    // Free any queued heap messages targeting this window
    MSG pending{};
    while (PeekMessageW(&pending, hwnd_, kMsgTaskUpdate, kMsgDiagReady, PM_REMOVE)) {
        if (pending.message == kMsgTaskUpdate) {
            delete reinterpret_cast<ProgressUpdate*>(pending.lParam);
        } else if (pending.message == kMsgDiagReady) {
            delete reinterpret_cast<FfmpegDiagnostics*>(pending.lParam);
        }
    }
    PostQuitMessage(0);
}

void MainWindow::CreateChildControls() {
    using namespace gui;

    grp_input_ = CreateGroupBox(hwnd_, instance_, IDC_GROUP_INPUT, L"Input Source (Local Media File or Authorized Direct URL)", ui_font_);
    lbl_source_ = CreateLabel(hwnd_, instance_, 0, L"Source:", ui_font_);
    edit_url_ = CreateEditBox(hwnd_, instance_, IDC_EDIT_URL, ui_font_);
    SendMessageW(edit_url_, EM_SETCUEBANNER, FALSE,
                 reinterpret_cast<LPARAM>(L"Select local file, drop media here, or paste an authorized direct URL..."));
    btn_paste_ = CreatePushButton(hwnd_, instance_, IDC_BTN_PASTE, L"&Paste", ui_font_);
    btn_browse_file_ = CreatePushButton(hwnd_, instance_, IDC_BTN_BROWSE_FILE, L"&Browse File...", ui_font_);
    btn_validate_ = CreatePushButton(hwnd_, instance_, IDC_BTN_VALIDATE, L"&Validate Source", ui_font_);
    lbl_selected_input_ = CreateLabel(hwnd_, instance_, IDC_STATIC_INPUT_DISPLAY,
                                      L"Selected: None (browse or drag-and-drop media files)", ui_font_, SS_PATHELLIPSIS);

    grp_output_ = CreateGroupBox(hwnd_, instance_, IDC_GROUP_OUTPUT, L"Output Format && Settings", ui_font_);
    lbl_format_ = CreateLabel(hwnd_, instance_, 0, L"Format:", ui_font_);
    combo_format_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_FORMAT, ui_font_);

    lbl_preset_ = CreateLabel(hwnd_, instance_, 0, L"Preset:", ui_font_);
    combo_preset_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_PRESET, ui_font_);

    lbl_bitrate_ = CreateLabel(hwnd_, instance_, IDC_LABEL_BITRATE, L"Bitrate:", ui_font_);
    combo_bitrate_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_BITRATE, ui_font_);

    lbl_quality_ = CreateLabel(hwnd_, instance_, IDC_LABEL_QUALITY, L"Vorbis Quality:", ui_font_);
    combo_quality_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_QUALITY, ui_font_);

    lbl_samplerate_ = CreateLabel(hwnd_, instance_, 0, L"Sample Rate:", ui_font_);
    combo_samplerate_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_SAMPLERATE, ui_font_);

    lbl_channels_ = CreateLabel(hwnd_, instance_, 0, L"Channels:", ui_font_);
    combo_channels_ = CreateDropDownList(hwnd_, instance_, IDC_COMBO_CHANNELS, ui_font_);

    lbl_output_dir_ = CreateLabel(hwnd_, instance_, 0, L"Output Folder:", ui_font_);
    edit_output_dir_ = CreateEditBox(hwnd_, instance_, IDC_EDIT_OUTPUT_DIR, ui_font_);
    btn_browse_folder_ = CreatePushButton(hwnd_, instance_, IDC_BTN_BROWSE_FOLDER, L"Browse &Folder...", ui_font_);

    btn_start_ = CreatePushButton(hwnd_, instance_, IDC_BTN_START, L"&Start Conversion", ui_font_, BS_DEFPUSHBUTTON);
    btn_cancel_ = CreatePushButton(hwnd_, instance_, IDC_BTN_CANCEL, L"&Cancel Task", ui_font_);
    btn_retry_ = CreatePushButton(hwnd_, instance_, IDC_BTN_RETRY, L"&Retry", ui_font_);
    btn_remove_ = CreatePushButton(hwnd_, instance_, IDC_BTN_REMOVE, L"Remo&ve", ui_font_);
    btn_open_output_ = CreatePushButton(hwnd_, instance_, IDC_BTN_OPEN_OUTPUT, L"&Open Output Folder", ui_font_);

    progress_bar_ = CreateProgressBarControl(hwnd_, instance_, IDC_PROGRESS_BAR);
    lbl_status_ = CreateLabel(hwnd_, instance_, IDC_STATIC_STATUS, L"Status: Initializing...", ui_font_);
    lbl_current_file_ = CreateLabel(hwnd_, instance_, IDC_STATIC_CURRENT_FILE, L"Current file: —", ui_font_, SS_PATHELLIPSIS);
    lbl_elapsed_ = CreateLabel(hwnd_, instance_, IDC_STATIC_ELAPSED, L"Elapsed: 00:00", ui_font_, SS_RIGHT);
    lbl_error_ = CreateLabel(hwnd_, instance_, IDC_STATIC_ERROR, L"", ui_font_, SS_ENDELLIPSIS);

    list_queue_ = CreateQueueListView(hwnd_, instance_, IDC_LIST_QUEUE, ui_font_);
    AddListViewColumn(list_queue_, 0, L"File", Scale(220));
    AddListViewColumn(list_queue_, 1, L"Format", Scale(165));
    AddListViewColumn(list_queue_, 2, L"Status", Scale(105));
    AddListViewColumn(list_queue_, 3, L"Progress", Scale(80));
    AddListViewColumn(list_queue_, 4, L"Output Location", Scale(330));
}

void MainWindow::PopulateInitialControlValues() {
    updating_controls_ = true;

    gui::PopulateComboBox(combo_format_, {
        std::wstring(OutputFormatToDisplayName(OutputFormat::Mp3)),
        std::wstring(OutputFormatToDisplayName(OutputFormat::Wav)),
        std::wstring(OutputFormatToDisplayName(OutputFormat::Ogg)),
        std::wstring(OutputFormatToDisplayName(OutputFormat::M4a))
    }, static_cast<int>(active_profile_.format));

    gui::PopulateComboBox(combo_preset_, {
        L"Low", L"Normal", L"High", L"Very High", L"Best Available", L"Custom"
    }, static_cast<int>(active_profile_.preset));

    std::vector<std::wstring> sr_items;
    sr_items.reserve(kSupportedSampleRatesHz.size());
    int sr_index = 2;
    for (size_t i = 0; i < kSupportedSampleRatesHz.size(); ++i) {
        sr_items.push_back(std::to_wstring(kSupportedSampleRatesHz[i]) + L" Hz");
        if (kSupportedSampleRatesHz[i] == active_profile_.sample_rate_hz) {
            sr_index = static_cast<int>(i);
        }
    }
    gui::PopulateComboBox(combo_samplerate_, sr_items, sr_index);

    gui::PopulateComboBox(combo_channels_, {
        L"Preserve Original", L"Mono", L"Stereo"
    }, static_cast<int>(active_profile_.channels));

    std::vector<std::wstring> quality_items;
    for (int q = kMinVorbisQuality; q <= kMaxVorbisQuality; ++q) {
        std::wstring label = std::to_wstring(q);
        if (q == -1) label += L" (Lowest)";
        else if (q == 4) label += L" (Normal)";
        else if (q == 10) label += L" (Highest)";
        quality_items.push_back(std::move(label));
    }
    gui::PopulateComboBox(combo_quality_, quality_items, active_profile_.vorbis_quality - kMinVorbisQuality);

    gui::SetControlText(edit_output_dir_, settings_.default_output_dir.wstring());

    updating_controls_ = false;
    SyncFormatSpecificControls();
}

void MainWindow::ApplyProfileToControls(const ConversionProfile& profile) {
    active_profile_ = profile;
    updating_controls_ = true;
    SendMessageW(combo_format_, CB_SETCURSEL, static_cast<WPARAM>(active_profile_.format), 0);
    SendMessageW(combo_preset_, CB_SETCURSEL, static_cast<WPARAM>(active_profile_.preset), 0);
    SendMessageW(combo_channels_, CB_SETCURSEL, static_cast<WPARAM>(active_profile_.channels), 0);
    updating_controls_ = false;
    SyncFormatSpecificControls();
}

void MainWindow::SyncFormatSpecificControls() {
    updating_controls_ = true;

    const auto fmt = active_profile_.format;
    if (fmt == OutputFormat::Mp3 || fmt == OutputFormat::M4a) {
        gui::SetControlText(lbl_bitrate_, L"Bitrate:");
        std::vector<std::wstring> bitrates;
        int br_idx = 3;
        for (size_t i = 0; i < kSupportedBitratesKbps.size(); ++i) {
            bitrates.push_back(std::to_wstring(kSupportedBitratesKbps[i]) + L" kbps");
            if (kSupportedBitratesKbps[i] == active_profile_.bitrate_kbps) {
                br_idx = static_cast<int>(i);
            }
        }
        gui::PopulateComboBox(combo_bitrate_, bitrates, br_idx);
        EnableWindow(combo_bitrate_, TRUE);
        EnableWindow(lbl_bitrate_, TRUE);

        EnableWindow(combo_quality_, FALSE);
        EnableWindow(lbl_quality_, FALSE);
    } else if (fmt == OutputFormat::Wav) {
        gui::SetControlText(lbl_bitrate_, L"PCM Depth:");
        gui::PopulateComboBox(combo_bitrate_, {
            L"16-bit PCM", L"24-bit PCM", L"32-bit Float"
        }, static_cast<int>(active_profile_.wav_depth));
        EnableWindow(combo_bitrate_, TRUE);
        EnableWindow(lbl_bitrate_, TRUE);

        EnableWindow(combo_quality_, FALSE);
        EnableWindow(lbl_quality_, FALSE);
    } else if (fmt == OutputFormat::Ogg) {
        gui::SetControlText(lbl_bitrate_, L"Bitrate:");
        gui::PopulateComboBox(combo_bitrate_, {L"N/A (Vorbis Quality)"}, 0);
        EnableWindow(combo_bitrate_, FALSE);
        EnableWindow(lbl_bitrate_, FALSE);

        SendMessageW(combo_quality_, CB_SETCURSEL,
                     static_cast<WPARAM>(active_profile_.vorbis_quality - kMinVorbisQuality), 0);
        EnableWindow(combo_quality_, TRUE);
        EnableWindow(lbl_quality_, TRUE);
    }

    for (size_t i = 0; i < kSupportedSampleRatesHz.size(); ++i) {
        if (kSupportedSampleRatesHz[i] == active_profile_.sample_rate_hz) {
            SendMessageW(combo_samplerate_, CB_SETCURSEL, static_cast<WPARAM>(i), 0);
            break;
        }
    }

    updating_controls_ = false;

    const auto validation = ValidateConversionProfile(active_profile_);
    if (!validation.valid) {
        SetStatusText(L"Profile warning", validation.error_message);
    } else {
        SetStatusText(L"Ready — " + DescribeConversionProfile(active_profile_));
    }
}

void MainWindow::LayoutControls(int width, int height) {
    const int pad = Scale(12);
    const int inner = Scale(10);
    const int gap = Scale(8);
    const int row_h = Scale(26);
    const int lbl_h = Scale(20);
    const int btn_h = Scale(28);
    const int usable_w = std::max(Scale(600), width - pad * 2);

    int y = pad;

    const int input_grp_h = Scale(94);
    MoveWindow(grp_input_, pad, y, usable_w, input_grp_h, TRUE);
    {
        int gx = pad + inner;
        int gy = y + Scale(22);
        const int gw = usable_w - inner * 2;
        const int lbl_w = Scale(58);
        const int b_paste_w = Scale(68);
        const int b_browse_w = Scale(104);
        const int b_val_w = Scale(114);
        const int edit_w = std::max(Scale(120), gw - lbl_w - b_paste_w - b_browse_w - b_val_w - gap * 4);

        MoveWindow(lbl_source_, gx, gy + Scale(4), lbl_w, lbl_h, TRUE);
        int cx = gx + lbl_w + gap;
        MoveWindow(edit_url_, cx, gy, edit_w, row_h, TRUE);
        cx += edit_w + gap;
        MoveWindow(btn_paste_, cx, gy, b_paste_w, row_h, TRUE);
        cx += b_paste_w + gap;
        MoveWindow(btn_browse_file_, cx, gy, b_browse_w, row_h, TRUE);
        cx += b_browse_w + gap;
        MoveWindow(btn_validate_, cx, gy, b_val_w, row_h, TRUE);

        MoveWindow(lbl_selected_input_, gx, gy + row_h + Scale(10), gw, lbl_h, TRUE);
    }
    y += input_grp_h + gap;

    const int output_grp_h = Scale(138);
    MoveWindow(grp_output_, pad, y, usable_w, output_grp_h, TRUE);
    {
        int gx = pad + inner;
        int gy = y + Scale(24);
        const int gw = usable_w - inner * 2;
        const int col_w = (gw - gap * 2) / 3;
        const int cap_w = Scale(96);
        const int ctl_w = std::max(Scale(90), col_w - cap_w - Scale(4));

        MoveWindow(lbl_format_, gx, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_format_, gx + cap_w, gy, ctl_w, Scale(200), TRUE);

        int c2 = gx + col_w + gap;
        MoveWindow(lbl_preset_, c2, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_preset_, c2 + cap_w, gy, ctl_w, Scale(200), TRUE);

        int c3 = gx + (col_w + gap) * 2;
        MoveWindow(lbl_bitrate_, c3, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_bitrate_, c3 + cap_w, gy, ctl_w, Scale(200), TRUE);

        gy += row_h + Scale(10);
        MoveWindow(lbl_quality_, gx, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_quality_, gx + cap_w, gy, ctl_w, Scale(220), TRUE);

        MoveWindow(lbl_samplerate_, c2, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_samplerate_, c2 + cap_w, gy, ctl_w, Scale(200), TRUE);

        MoveWindow(lbl_channels_, c3, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(combo_channels_, c3 + cap_w, gy, ctl_w, Scale(200), TRUE);

        gy += row_h + Scale(12);
        const int b_folder_w = Scale(118);
        const int out_edit_w = std::max(Scale(160), gw - cap_w - b_folder_w - gap * 2);
        MoveWindow(lbl_output_dir_, gx, gy + Scale(4), cap_w, lbl_h, TRUE);
        MoveWindow(edit_output_dir_, gx + cap_w, gy, out_edit_w, row_h, TRUE);
        MoveWindow(btn_browse_folder_, gx + cap_w + out_edit_w + gap, gy, b_folder_w, row_h, TRUE);
    }
    y += output_grp_h + gap;

    {
        int ax = pad;
        const int b_start_w = Scale(138);
        const int b_cancel_w = Scale(104);
        const int b_retry_w = Scale(80);
        const int b_remove_w = Scale(84);
        const int b_open_w = Scale(146);

        MoveWindow(btn_start_, ax, y, b_start_w, btn_h, TRUE);
        ax += b_start_w + gap;
        MoveWindow(btn_cancel_, ax, y, b_cancel_w, btn_h, TRUE);
        ax += b_cancel_w + gap;
        MoveWindow(btn_retry_, ax, y, b_retry_w, btn_h, TRUE);
        ax += b_retry_w + gap;
        MoveWindow(btn_remove_, ax, y, b_remove_w, btn_h, TRUE);

        MoveWindow(btn_open_output_, pad + usable_w - b_open_w, y, b_open_w, btn_h, TRUE);
    }
    y += btn_h + gap;

    MoveWindow(progress_bar_, pad, y, usable_w, Scale(20), TRUE);
    y += Scale(24);

    const int elapsed_w = Scale(125);
    const int left_status_w = (usable_w - elapsed_w - gap * 2) / 2;
    MoveWindow(lbl_status_, pad, y, left_status_w, lbl_h, TRUE);
    MoveWindow(lbl_current_file_, pad + left_status_w + gap, y, left_status_w, lbl_h, TRUE);
    MoveWindow(lbl_elapsed_, pad + usable_w - elapsed_w, y, elapsed_w, lbl_h, TRUE);
    y += lbl_h + Scale(2);

    MoveWindow(lbl_error_, pad, y, usable_w, lbl_h, TRUE);
    y += lbl_h + Scale(6);

    const int list_h = std::max(Scale(120), height - y - pad);
    MoveWindow(list_queue_, pad, y, usable_w, list_h, TRUE);
}

void MainWindow::OnSize(int width, int height) {
    if (width > 0 && height > 0) {
        LayoutControls(width, height);
    }
}

void MainWindow::OnDpiChanged(UINT new_dpi, const RECT* suggested_rect) {
    dpi_ = new_dpi;
    UpdateUiFont();
    ApplyFontToAllChildren();
    if (suggested_rect != nullptr) {
        SetWindowPos(hwnd_,
                     nullptr,
                     suggested_rect->left,
                     suggested_rect->top,
                     suggested_rect->right - suggested_rect->left,
                     suggested_rect->bottom - suggested_rect->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    LayoutControls(rc.right - rc.left, rc.bottom - rc.top);
}

void MainWindow::OnDropFiles(HDROP hdrop) {
    const UINT count = DragQueryFileW(hdrop, 0xFFFFFFFF, nullptr, 0);
    std::vector<std::filesystem::path> dropped;
    dropped.reserve(count);
    for (UINT i = 0; i < count; ++i) {
        const UINT len = DragQueryFileW(hdrop, i, nullptr, 0);
        if (len > 0) {
            std::wstring path(len + 1, L'\0');
            DragQueryFileW(hdrop, i, path.data(), len + 1);
            path.resize(len);
            dropped.emplace_back(std::move(path));
        }
    }
    DragFinish(hdrop);

    if (!dropped.empty()) {
        selected_files_ = std::move(dropped);
        last_input_dir_ = selected_files_.front().parent_path();
        gui::SetControlText(edit_url_, selected_files_.front().wstring());
        if (selected_files_.size() == 1) {
            SetSelectedInputSummary(L"Selected: " + selected_files_.front().filename().wstring());
        } else {
            SetSelectedInputSummary(L"Selected: " + std::to_wstring(selected_files_.size()) +
                                    L" files (first: " + selected_files_.front().filename().wstring() + L")");
        }
        OnValidateSource();
    }
}

void MainWindow::OnDiagnosticsReady(std::unique_ptr<FfmpegDiagnostics> diag) {
    diagnostics_ = std::move(*diag);
    diagnostics_loaded_ = true;
    if (worker_manager_) {
        worker_manager_->SetDiagnosticsCache(diagnostics_);
    }

    if (diagnostics_.ffmpeg_found) {
        Logger::Instance().Info(L"FFmpeg detected: " + diagnostics_.version_line + L" [" + diagnostics_.license_summary + L"]");
        SetStatusText(L"Ready — " + DescribeConversionProfile(active_profile_));
    } else {
        Logger::Instance().Warn(L"FFmpeg not found: " + diagnostics_.error_message);
        SetStatusText(L"FFmpeg unavailable", diagnostics_.error_message);
    }
}

void MainWindow::OnTaskUpdate(std::unique_ptr<ProgressUpdate> update) {
    const LPARAM key = static_cast<LPARAM>(update->task_id);
    int row = gui::FindListViewRowByData(list_queue_, key);
    const std::wstring pct_text = std::to_wstring(static_cast<int>(update->progress_percent + 0.5)) + L"%";
    const std::wstring state_text(TaskStateToDisplayName(update->state));

    if (row < 0) {
        row = gui::InsertListViewRow(
            list_queue_,
            key,
            update->display_name,
            update->profile_summary,
            state_text,
            pct_text,
            update->output_path);
        if (row >= 0) {
            ListView_SetItemState(list_queue_, row, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
        }
    } else {
        gui::UpdateListViewSubItem(list_queue_, row, 2, state_text);
        gui::UpdateListViewSubItem(list_queue_, row, 3, pct_text);
        if (!update->output_path.empty()) {
            gui::UpdateListViewSubItem(list_queue_, row, 4, update->output_path);
        }
    }

    auto it = ui_tasks_.find(update->task_id);
    if (it != ui_tasks_.end()) {
        it->second.last_state = update->state;
    }

    const int bar_pos = (update->state == TaskState::Cancelled || update->state == TaskState::Failed)
        ? 0
        : static_cast<int>(update->progress_percent + 0.5);
    SendMessageW(progress_bar_, PBM_SETPOS, static_cast<WPARAM>(bar_pos), 0);
    gui::SetControlText(lbl_current_file_, L"Current file: " + update->display_name);
    gui::SetControlText(lbl_elapsed_, L"Elapsed: " + FormatDurationSeconds(update->elapsed_seconds));

    if (update->state == TaskState::Failed) {
        SetStatusText(L"Task failed", update->error_message);
        Logger::Instance().Error(L"Task #" + std::to_wstring(update->task_id) + L" (" + update->display_name +
                                 L") failed: " + update->error_message);
        if (!update->technical_details.empty()) {
            Logger::Instance().Error(L"Task #" + std::to_wstring(update->task_id) + L" FFmpeg stderr: " +
                                     Utf8ToWide(update->technical_details.substr(0, 1024)));
        }
    } else if (update->state == TaskState::Cancelled) {
        SetStatusText(L"Task cancelled");
        Logger::Instance().Info(L"Task #" + std::to_wstring(update->task_id) + L" cancelled.");
    } else if (update->state == TaskState::Completed) {
        SetStatusText(L"Completed — " + update->display_name + L" (" + FormatByteSize(update->output_size_bytes) + L")");
        Logger::Instance().Info(L"Task #" + std::to_wstring(update->task_id) + L" completed -> " + update->output_path);
    } else {
        std::wstring status = state_text + L" (" + pct_text + L")";
        if (!update->speed_text.empty()) {
            status += L" [" + update->speed_text + L"]";
        }
        SetStatusText(status);
    }

    if (update->is_final_record) {
        RecordCompletedTaskInHistory(*update);
    }
}

void MainWindow::RecordCompletedTaskInHistory(const ProgressUpdate& update) {
    if (!history_repo_) return;

    HistoryRecord rec{};
    rec.task_id = update.task_id;
    rec.output_filename = update.output_path;
    rec.profile_summary = update.profile_summary;
    rec.duration_seconds = update.duration_seconds;
    rec.output_size_bytes = update.output_size_bytes;
    rec.completed_timestamp = NowEpochSeconds();
    rec.task_status = std::wstring(TaskStateToDisplayName(update.state));
    rec.error_summary = update.error_message;

    const auto it = ui_tasks_.find(update.task_id);
    if (it != ui_tasks_.end()) {
        rec.input_filename = it->second.source_input;
        rec.source_type = std::wstring(SourceKindToDisplayName(it->second.source_kind));
        rec.output_format = std::wstring(OutputFormatToShortCode(it->second.profile.format));
        rec.bitrate_kbps = it->second.profile.bitrate_kbps;
        rec.vorbis_quality = it->second.profile.vorbis_quality;
        rec.wav_depth = static_cast<int>(it->second.profile.wav_depth);
        rec.sample_rate = it->second.profile.sample_rate_hz;
        rec.channels = static_cast<int>(it->second.profile.channels);
        rec.created_timestamp = it->second.created_epoch;
    } else {
        rec.input_filename = update.display_name;
        rec.source_type = L"Local File";
        rec.output_format = std::wstring(OutputFormatToShortCode(active_profile_.format));
        rec.created_timestamp = rec.completed_timestamp;
    }

    history_repo_->Insert(rec);
}

void MainWindow::OnCommand(WORD id, WORD notify_code, HWND control) {
    (void)control;
    switch (id) {
        case IDM_FILE_OPEN:
        case IDC_BTN_BROWSE_FILE:
            OnBrowseFiles();
            break;

        case IDC_BTN_PASTE:
            OnPasteUrl();
            break;

        case IDC_BTN_VALIDATE:
            OnValidateSource();
            break;

        case IDM_FILE_OUTPUT_FOLDER:
        case IDC_BTN_BROWSE_FOLDER:
            OnBrowseOutputFolder();
            break;

        case IDM_FILE_OPEN_OUTPUT:
        case IDC_BTN_OPEN_OUTPUT:
            OnOpenOutputFolder();
            break;

        case IDC_COMBO_FORMAT:
            if (notify_code == CBN_SELCHANGE && !updating_controls_) {
                OnFormatChanged();
            }
            break;

        case IDC_COMBO_PRESET:
            if (notify_code == CBN_SELCHANGE && !updating_controls_) {
                OnPresetChanged();
            }
            break;

        case IDC_COMBO_BITRATE:
        case IDC_COMBO_QUALITY:
        case IDC_COMBO_SAMPLERATE:
        case IDC_COMBO_CHANNELS:
            if (notify_code == CBN_SELCHANGE && !updating_controls_) {
                OnManualProfileControlChanged();
            }
            break;

        case IDC_BTN_START:
            OnStartConversion();
            break;

        case IDC_BTN_CANCEL:
            OnCancelTask();
            break;

        case IDC_BTN_RETRY:
            OnRetryTask();
            break;

        case IDC_BTN_REMOVE:
            OnRemoveTask();
            break;

        case IDM_TOOLS_HISTORY:
            OnShowHistory();
            break;

        case IDM_TOOLS_DIAGNOSTICS:
            OnShowDiagnostics();
            break;

        case IDM_TOOLS_OPEN_LOGS:
            gui::OpenFolderInExplorer(hwnd_, GetLogsDirectory());
            break;

        case IDM_TOOLS_CLEAR_FINISHED:
            OnClearFinishedTasks();
            break;

        case IDM_SETTINGS_PREFERENCES:
            OnShowPreferences();
            break;

        case IDM_HELP_USER_GUIDE:
            gui::ShowQuickHelpDialog(hwnd_);
            break;

        case IDM_HELP_ABOUT: {
            std::wstring extra;
            if (diagnostics_loaded_ && diagnostics_.ffmpeg_found) {
                extra = L"Bundled Engine: " + diagnostics_.version_line + L"\nLicense: " + diagnostics_.license_summary;
            }
            gui::ShowAboutDialog(hwnd_, extra);
            break;
        }

        case IDM_FILE_EXIT:
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            break;

        default:
            break;
    }
}

void MainWindow::OnPasteUrl() {
    const std::wstring text = TrimWhitespace(gui::ReadClipboardText(hwnd_));
    if (text.empty()) {
        SetStatusText(L"Clipboard has no text to paste.");
        return;
    }
    selected_files_.clear();
    gui::SetControlText(edit_url_, text);
    OnValidateSource();
}

void MainWindow::OnBrowseFiles() {
    auto files = gui::ShowOpenMediaFilesDialog(hwnd_, last_input_dir_);
    if (files.empty()) {
        return;
    }
    selected_files_ = std::move(files);
    last_input_dir_ = selected_files_.front().parent_path();
    gui::SetControlText(edit_url_, selected_files_.front().wstring());

    if (selected_files_.size() == 1) {
        SetSelectedInputSummary(L"Selected: " + selected_files_.front().filename().wstring());
    } else {
        SetSelectedInputSummary(L"Selected: " + std::to_wstring(selected_files_.size()) +
                                L" local media files (first: " + selected_files_.front().filename().wstring() + L")");
    }
    OnValidateSource();
}

void MainWindow::OnValidateSource() {
    const std::wstring input = gui::GetControlText(edit_url_);
    const auto res = ValidateUserSourceInput(input);
    if (!res.ok) {
        SetSelectedInputSummary(L"Source (" + std::wstring(SourceKindToDisplayName(res.kind)) + L"): Validation failed");
        SetStatusText(L"Validation failed", res.message);
        if (res.kind == SourceKind::YouTubeUrl) {
            MessageBoxW(hwnd_, res.message.c_str(), L"Unsupported Source — YouTube Policy", MB_OK | MB_ICONINFORMATION);
        }
        return;
    }

    if (res.kind == SourceKind::LocalFile) {
        if (selected_files_.empty() || selected_files_.front().wstring() != res.normalized_source) {
            selected_files_.clear();
            selected_files_.emplace_back(res.normalized_source);
        }

        // Run FFprobe inspection on local media if FFprobe is available
        if (diagnostics_loaded_ && !diagnostics_.ffprobe_found) {
            SetSelectedInputSummary(L"Selected: " + std::filesystem::path(res.normalized_source).filename().wstring() +
                                    L" — " + res.message);
            SetStatusText(res.message, L"FFprobe unavailable for deep media inspection.");
            return;
        }
        FfprobeRunner probe;
        const auto media = probe.ProbeFile(res.normalized_source);
        if (!media.valid || !media.HasAudioStream()) {
            SetSelectedInputSummary(L"Invalid media: " + std::filesystem::path(res.normalized_source).filename().wstring());
            SetStatusText(L"Validation failed", media.error_message);
            return;
        }

        const std::wstring summary = FormatMediaSummary(media);
        if (selected_files_.size() > 1) {
            SetSelectedInputSummary(L"Selected: " + std::to_wstring(selected_files_.size()) + L" files | First: " + summary);
        } else {
            SetSelectedInputSummary(L"Selected: " + std::filesystem::path(res.normalized_source).filename().wstring() +
                                    L" | " + summary);
        }
        SetStatusText(L"Source validated — ready to convert.");
    } else if (res.kind == SourceKind::AuthorizedDirectUrl) {
        selected_files_.clear();
        const auto policy = UrlPolicy::EvaluateUrl(res.normalized_source, true);
        if (!policy.Allowed()) {
            SetSelectedInputSummary(L"URL blocked by security policy");
            SetStatusText(L"URL rejected", policy.message);
            return;
        }
        SetSelectedInputSummary(L"Authorized Direct URL: " + policy.parsed.host + L" (" + res.suggested_stem + L")");
        SetStatusText(L"Direct URL passed security & DNS SSRF validation.");
    }
}

void MainWindow::OnBrowseOutputFolder() {
    const std::filesystem::path current(gui::GetControlText(edit_output_dir_));
    auto chosen = gui::ShowSelectFolderDialog(hwnd_, current);
    if (chosen.has_value()) {
        gui::SetControlText(edit_output_dir_, chosen->wstring());
        settings_.default_output_dir = *chosen;
        SetStatusText(L"Output directory updated.");
    }
}

void MainWindow::OnOpenOutputFolder() {
    const std::filesystem::path out_dir(TrimWhitespace(gui::GetControlText(edit_output_dir_)));
    if (out_dir.empty() || !gui::OpenFolderInExplorer(hwnd_, out_dir)) {
        SetStatusText(L"Unable to open output folder", L"Output folder path is invalid or inaccessible.");
    }
}

void MainWindow::OnFormatChanged() {
    const int idx = gui::GetComboSelectedIndex(combo_format_);
    if (idx < 0 || idx > 3) return;
    active_profile_.format = static_cast<OutputFormat>(idx);
    if (active_profile_.preset != QualityPreset::Custom) {
        ApplyQualityPreset(active_profile_, active_profile_.preset);
    } else if (active_profile_.format == OutputFormat::Mp3 && active_profile_.sample_rate_hz > 48000) {
        active_profile_.sample_rate_hz = 48000;
    }
    SyncFormatSpecificControls();
}

void MainWindow::OnPresetChanged() {
    const int idx = gui::GetComboSelectedIndex(combo_preset_);
    if (idx < 0 || idx > 5) return;
    ApplyQualityPreset(active_profile_, static_cast<QualityPreset>(idx));
    SyncFormatSpecificControls();
}

void MainWindow::OnManualProfileControlChanged() {
    active_profile_ = ReadProfileFromControls();
    updating_controls_ = true;
    active_profile_.preset = QualityPreset::Custom;
    SendMessageW(combo_preset_, CB_SETCURSEL, static_cast<WPARAM>(QualityPreset::Custom), 0);
    updating_controls_ = false;

    const auto validation = ValidateConversionProfile(active_profile_);
    if (!validation.valid) {
        SetStatusText(L"Profile warning", validation.error_message);
    } else {
        SetStatusText(L"Custom profile — " + DescribeConversionProfile(active_profile_));
    }
}

ConversionProfile MainWindow::ReadProfileFromControls() const {
    ConversionProfile p = active_profile_;

    const int fmt_idx = gui::GetComboSelectedIndex(combo_format_);
    if (fmt_idx >= 0 && fmt_idx <= 3) p.format = static_cast<OutputFormat>(fmt_idx);

    const int preset_idx = gui::GetComboSelectedIndex(combo_preset_);
    if (preset_idx >= 0 && preset_idx <= 5) p.preset = static_cast<QualityPreset>(preset_idx);

    const int br_idx = gui::GetComboSelectedIndex(combo_bitrate_);
    if (p.format == OutputFormat::Mp3 || p.format == OutputFormat::M4a) {
        if (br_idx >= 0 && br_idx < static_cast<int>(kSupportedBitratesKbps.size())) {
            p.bitrate_kbps = kSupportedBitratesKbps[static_cast<size_t>(br_idx)];
        }
    } else if (p.format == OutputFormat::Wav) {
        if (br_idx >= 0 && br_idx <= 2) {
            p.wav_depth = static_cast<WavBitDepth>(br_idx);
        }
    }

    const int q_idx = gui::GetComboSelectedIndex(combo_quality_);
    if (p.format == OutputFormat::Ogg && q_idx >= 0) {
        p.vorbis_quality = kMinVorbisQuality + q_idx;
    }

    const int sr_idx = gui::GetComboSelectedIndex(combo_samplerate_);
    if (sr_idx >= 0 && sr_idx < static_cast<int>(kSupportedSampleRatesHz.size())) {
        p.sample_rate_hz = kSupportedSampleRatesHz[static_cast<size_t>(sr_idx)];
    }

    const int ch_idx = gui::GetComboSelectedIndex(combo_channels_);
    if (ch_idx >= 0 && ch_idx <= 2) p.channels = static_cast<ChannelMode>(ch_idx);

    return p;
}

void MainWindow::OnStartConversion() {
    active_profile_ = ReadProfileFromControls();
    const auto prof_val = ValidateConversionProfile(active_profile_);
    if (!prof_val.valid) {
        SetStatusText(L"Invalid output profile", prof_val.error_message);
        return;
    }

    if (diagnostics_loaded_ && !diagnostics_.ffmpeg_found) {
        SetStatusText(L"FFmpeg unavailable", diagnostics_.error_message);
        return;
    }

    const std::filesystem::path out_dir(TrimWhitespace(gui::GetControlText(edit_output_dir_)));
    if (!CanWriteToDirectory(out_dir)) {
        SetStatusText(L"Output folder error", L"Output directory cannot be created or written to.");
        return;
    }

    const std::wstring input = TrimWhitespace(gui::GetControlText(edit_url_));
    const auto primary_val = ValidateUserSourceInput(input);
    if (!primary_val.ok) {
        SetStatusText(L"Cannot start task", primary_val.message);
        if (primary_val.kind == SourceKind::YouTubeUrl) {
            MessageBoxW(hwnd_, primary_val.message.c_str(), L"Unsupported Source — YouTube Policy", MB_OK | MB_ICONINFORMATION);
        }
        return;
    }

    // Build list of tasks (supports batch multi-select local files or single URL/file)
    std::vector<std::pair<std::wstring, SourceValidationResult>> sources_to_queue;
    if (primary_val.kind == SourceKind::LocalFile && selected_files_.size() > 1 &&
        selected_files_.front().lexically_normal().wstring() == primary_val.normalized_source) {
        for (const auto& f : selected_files_) {
            auto v = ValidateUserSourceInput(f.wstring());
            if (v.ok) {
                sources_to_queue.emplace_back(v.normalized_source, std::move(v));
            }
        }
    } else {
        sources_to_queue.emplace_back(primary_val.normalized_source, primary_val);
    }

    int queued_count = 0;
    for (const auto& [src_str, src_val] : sources_to_queue) {
        const auto target_path = BuildOutputFilePath(
            out_dir, src_val.suggested_stem, OutputFormatToExtension(active_profile_.format));

        bool overwrite = !settings_.confirm_before_overwrite;
        bool auto_rename = false;
        std::error_code ec;
        if (std::filesystem::exists(target_path, ec) && settings_.confirm_before_overwrite) {
            const std::wstring prompt =
                L"Output file already exists:\n" + target_path.wstring() +
                L"\n\nYes = Overwrite existing file\nNo = Save with a unique name\nCancel = Skip this file";
            const int choice = MessageBoxW(hwnd_, prompt.c_str(), L"Confirm Overwrite", MB_YESNOCANCEL | MB_ICONQUESTION);
            if (choice == IDCANCEL) {
                continue;
            }
            overwrite = (choice == IDYES);
            auto_rename = (choice == IDNO);
        }

        ConversionTask task{};
        task.source_input = src_str;
        task.source_kind = src_val.kind;
        task.display_name = (src_val.kind == SourceKind::LocalFile)
            ? std::filesystem::path(src_str).filename().wstring()
            : src_val.suggested_stem;
        task.output_dir = out_dir;
        task.output_stem = src_val.suggested_stem;
        task.output_path = auto_rename ? MakeUniqueOutputPath(target_path) : target_path;
        task.profile = active_profile_;
        task.overwrite_existing = overwrite;
        task.auto_rename_if_exists = auto_rename;
        task.temp_dir = settings_.temp_directory;

        UiTaskMeta meta{};
        meta.source_input = task.source_input;
        meta.source_kind = task.source_kind;
        meta.profile = task.profile;
        meta.created_epoch = NowEpochSeconds();

        const auto task_id = worker_manager_->SubmitTask(std::move(task));
        if (task_id > 0) {
            ui_tasks_[task_id] = std::move(meta);
            Logger::Instance().Info(L"Queued task #" + std::to_wstring(task_id) + L" (" +
                                    DescribeConversionProfile(active_profile_) + L")");
            ++queued_count;
        } else {
            SetStatusText(L"Queue full", L"Maximum task queue capacity reached. Wait for active tasks to finish.");
            break;
        }
    }

    if (queued_count > 0) {
        PersistCurrentPreferences();
        SetStatusText(L"Queued " + std::to_wstring(queued_count) + L" task(s).");
    }
}

void MainWindow::OnCancelTask() {
    int row = gui::GetSelectedListViewRow(list_queue_);
    if (row < 0) {
        // Fallback: automatically pick the first active (non-terminal) task in the queue
        const int count = ListView_GetItemCount(list_queue_);
        for (int i = 0; i < count; ++i) {
            const auto candidate_id = static_cast<std::uint64_t>(gui::GetListViewRowData(list_queue_, i));
            const auto it = ui_tasks_.find(candidate_id);
            if (it != ui_tasks_.end() && !IsTerminalTaskState(it->second.last_state)) {
                row = i;
                break;
            }
        }
    }
    if (row < 0) {
        SetStatusText(L"No active task to cancel.");
        return;
    }
    const auto task_id = static_cast<std::uint64_t>(gui::GetListViewRowData(list_queue_, row));
    if (worker_manager_ && worker_manager_->CancelTask(task_id)) {
        SetStatusText(L"Cancellation requested for task #" + std::to_wstring(task_id) + L".");
    } else {
        SetStatusText(L"Selected task is already finished.");
    }
}

void MainWindow::OnRetryTask() {
    const int row = gui::GetSelectedListViewRow(list_queue_);
    if (row < 0) {
        SetStatusText(L"Select a failed or cancelled task to retry.");
        return;
    }
    const auto task_id = static_cast<std::uint64_t>(gui::GetListViewRowData(list_queue_, row));
    if (worker_manager_ && worker_manager_->RetryTask(task_id)) {
        SetStatusText(L"Retrying task #" + std::to_wstring(task_id) + L".");
    } else {
        SetStatusText(L"Only failed or cancelled tasks can be retried.");
    }
}

void MainWindow::OnRemoveTask() {
    const int row = gui::GetSelectedListViewRow(list_queue_);
    if (row < 0) {
        SetStatusText(L"Select a task in the queue to remove.");
        return;
    }
    const auto task_id = static_cast<std::uint64_t>(gui::GetListViewRowData(list_queue_, row));
    if (worker_manager_ && worker_manager_->RemoveTask(task_id)) {
        ListView_DeleteItem(list_queue_, row);
        ui_tasks_.erase(task_id);
        SetStatusText(L"Task removed from queue.");
    } else {
        SetStatusText(L"Cannot remove an active task — cancel it first.");
    }
}

void MainWindow::OnClearFinishedTasks() {
    const int count = ListView_GetItemCount(list_queue_);
    for (int i = count - 1; i >= 0; --i) {
        const auto task_id = static_cast<std::uint64_t>(gui::GetListViewRowData(list_queue_, i));
        const auto it = ui_tasks_.find(task_id);
        if (it == ui_tasks_.end() || IsTerminalTaskState(it->second.last_state)) {
            if (worker_manager_) worker_manager_->RemoveTask(task_id);
            ListView_DeleteItem(list_queue_, i);
            ui_tasks_.erase(task_id);
        }
    }
    SetStatusText(L"Cleared finished tasks.");
}

void MainWindow::OnShowHistory() {
    if (!history_repo_) {
        MessageBoxW(hwnd_,
                    L"Conversion history database is currently unavailable.",
                    L"Conversion History",
                    MB_OK | MB_ICONWARNING);
        return;
    }
    auto reconvert = gui::ShowHistoryDialog(hwnd_, instance_, *history_repo_);
    if (reconvert.has_value()) {
        selected_files_.clear();
        gui::SetControlText(edit_url_, reconvert->input_filename);
        ApplyProfileToControls(reconvert->ToConversionProfile());
        if (!reconvert->output_filename.empty()) {
            const auto out_parent = std::filesystem::path(reconvert->output_filename).parent_path();
            if (!out_parent.empty()) {
                gui::SetControlText(edit_output_dir_, out_parent.wstring());
            }
        }
        OnValidateSource();
        SetStatusText(L"Loaded saved settings from history — click Start Conversion to reconvert.");
    }
}

void MainWindow::OnShowPreferences() {
    AppSettings edited = settings_;
    if (gui::ShowPreferencesDialog(hwnd_, instance_, edited)) {
        settings_ = edited;
        gui::SetControlText(edit_output_dir_, settings_.default_output_dir.wstring());
        if (worker_manager_) {
            worker_manager_->ConfigureConcurrency(settings_.max_worker_count, settings_.max_concurrent_ffmpeg);
            const int max_dl_mb = settings_.max_download_mb;
            worker_manager_->SetDownloadHandler(
                [max_dl_mb](const std::wstring& url,
                            const std::filesystem::path& temp_dir,
                            std::atomic<bool>* cancel_flag,
                            const std::function<void(double)>& on_prog) -> DownloadResult {
                    HttpDownloadConfig cfg{};
                    cfg.max_download_bytes = static_cast<std::uint64_t>(max_dl_mb) * 1024ULL * 1024ULL;
                    WinHttpClient client(cfg);
                    return client.DownloadAuthorizedMedia(url, temp_dir, cancel_flag, on_prog);
                });
        }
        PersistCurrentPreferences();
        SetStatusText(L"Preferences saved (workers: " + std::to_wstring(settings_.max_worker_count) + L").");
    }
}

void MainWindow::OnShowDiagnostics() {
    if (!diagnostics_loaded_) {
        FfmpegRunner runner;
        diagnostics_ = runner.RunDiagnostics();
        diagnostics_loaded_ = true;
    }
    gui::ShowDiagnosticsDialog(hwnd_, diagnostics_, db_.IsOpen(), GetDatabasePath(), Logger::Instance().CurrentLogPath());
}

void MainWindow::PersistCurrentPreferences() {
    if (!settings_store_) return;
    if (settings_.remember_last_format) {
        settings_.default_profile = active_profile_;
    }
    if (settings_.remember_last_folder && !last_input_dir_.empty()) {
        settings_.last_input_folder = last_input_dir_;
    }
    const std::wstring out_text = TrimWhitespace(gui::GetControlText(edit_output_dir_));
    if (!out_text.empty()) {
        settings_.default_output_dir = out_text;
    }
    settings_store_->Save(settings_);
}

void MainWindow::SetStatusText(const std::wstring& status, const std::wstring& error) {
    gui::SetControlText(lbl_status_, L"Status: " + status);
    gui::SetControlText(lbl_error_, error.empty() ? L"" : (L"Error: " + error));
}

void MainWindow::SetSelectedInputSummary(const std::wstring& summary) {
    gui::SetControlText(lbl_selected_input_, summary);
}

} // namespace soniclite
