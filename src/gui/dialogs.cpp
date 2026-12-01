#include "gui/dialogs.h"

#include "app/app_config.h"
#include "gui/controls.h"
#include "utilities/path_utils.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <ctime>
#include <iomanip>
#include <sstream>
#include <system_error>

namespace soniclite::gui {

namespace {

void SetDialogInitialFolder(IFileDialog* dialog, const std::filesystem::path& dir) {
    if (dialog == nullptr || dir.empty()) {
        return;
    }
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        return;
    }
    IShellItem* item = nullptr;
    if (SUCCEEDED(SHCreateItemFromParsingName(dir.c_str(), nullptr, IID_PPV_ARGS(&item))) && item != nullptr) {
        dialog->SetFolder(item);
        item->Release();
    }
}

HFONT CreateDialogUiFont(HWND hwnd) {
    UINT dpi = 96;
    if (hwnd != nullptr) {
        const UINT d = GetDpiForWindow(hwnd);
        if (d != 0) dpi = d;
    }
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, dpi)) {
        HFONT f = CreateFontIndirectW(&ncm.lfMessageFont);
        if (f != nullptr) return f;
    }
    return static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
}

int ScaleForHwnd(HWND hwnd, int px) {
    UINT dpi = hwnd ? GetDpiForWindow(hwnd) : 96;
    if (dpi == 0) dpi = 96;
    return MulDiv(px, static_cast<int>(dpi), 96);
}

std::wstring FormatEpochLocal(std::int64_t epoch) {
    if (epoch <= 0) return L"—";
    const std::time_t tt = static_cast<std::time_t>(epoch);
    std::tm local_tm{};
    localtime_s(&local_tm, &tt);
    std::wostringstream oss;
    oss << std::put_time(&local_tm, L"%Y-%m-%d %H:%M");
    return oss.str();
}

void RunModalWindowLoop(HWND owner, HWND dialog_hwnd, bool& done_flag) {
    if (owner != nullptr) {
        EnableWindow(owner, FALSE);
    }
    ShowWindow(dialog_hwnd, SW_SHOW);
    UpdateWindow(dialog_hwnd);

    MSG msg{};
    while (!done_flag && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (!IsWindow(dialog_hwnd)) {
            break;
        }
        if (!IsDialogMessageW(dialog_hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (owner != nullptr) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    if (IsWindow(dialog_hwnd)) {
        DestroyWindow(dialog_hwnd);
    }
}

// ---------------------- Preferences Modal Window ----------------------

struct PrefsDialogState {
    AppSettings* settings = nullptr;
    HINSTANCE instance = nullptr;
    HWND owner = nullptr;
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    bool saved = false;
    bool done = false;

    HWND edit_out_dir = nullptr;
    HWND btn_browse_out = nullptr;
    HWND chk_confirm_overwrite = nullptr;
    HWND chk_remember_format = nullptr;
    HWND chk_remember_folder = nullptr;
    HWND combo_workers = nullptr;
    HWND combo_ffmpeg = nullptr;
    HWND edit_temp_dir = nullptr;
    HWND btn_browse_temp = nullptr;
    HWND chk_cleanup_temp = nullptr;
    HWND edit_max_dl_mb = nullptr;
};

constexpr int kIdPrefBrowseOut = 3001;
constexpr int kIdPrefBrowseTemp = 3002;
constexpr int kIdPrefSave = IDOK;
constexpr int kIdPrefCancel = IDCANCEL;

LRESULT CALLBACK PrefsDialogProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    PrefsDialogState* st = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        st = static_cast<PrefsDialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
    } else {
        st = reinterpret_cast<PrefsDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (st == nullptr) {
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    switch (msg) {
        case WM_CREATE: {
            st->font = CreateDialogUiFont(hwnd);
            auto s = [&](int px) { return ScaleForHwnd(hwnd, px); };

            int y = s(14);
            const int x = s(16);
            const int w = s(490);
            const int lbl_w = s(165);
            const int row_h = s(24);
            const int browse_w = s(86);

            // Default output folder
            HWND l1 = CreateLabel(hwnd, st->instance, 0, L"Default Output Folder:", st->font);
            MoveWindow(l1, x, y + s(3), lbl_w, s(20), TRUE);
            st->edit_out_dir = CreateEditBox(hwnd, st->instance, 0, st->font);
            MoveWindow(st->edit_out_dir, x + lbl_w, y, w - lbl_w - browse_w - s(6), row_h, TRUE);
            SetControlText(st->edit_out_dir, st->settings->default_output_dir.wstring());
            st->btn_browse_out = CreatePushButton(hwnd, st->instance, kIdPrefBrowseOut, L"Browse...", st->font);
            MoveWindow(st->btn_browse_out, x + w - browse_w, y, browse_w, row_h, TRUE);
            y += s(34);

            // Checkboxes
            auto make_chk = [&](const wchar_t* text, bool checked) {
                HWND c = CreateWindowExW(0, L"BUTTON", text,
                                         WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
                                         x, y, w, s(22), hwnd, nullptr, st->instance, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(st->font), TRUE);
                SendMessageW(c, BM_SETCHECK, checked ? BST_CHECKED : BST_UNCHECKED, 0);
                y += s(26);
                return c;
            };
            st->chk_confirm_overwrite = make_chk(L"Confirm before overwriting existing output files", st->settings->confirm_before_overwrite);
            st->chk_remember_format = make_chk(L"Remember last selected output format", st->settings->remember_last_format);
            st->chk_remember_folder = make_chk(L"Remember last selected input folder", st->settings->remember_last_folder);
            y += s(8);

            // Worker count
            HWND l2 = CreateLabel(hwnd, st->instance, 0, L"Worker Threads (1-4):", st->font);
            MoveWindow(l2, x, y + s(3), lbl_w, s(20), TRUE);
            st->combo_workers = CreateDropDownList(hwnd, st->instance, 0, st->font);
            MoveWindow(st->combo_workers, x + lbl_w, y, s(120), s(160), TRUE);
            PopulateComboBox(st->combo_workers, {L"1", L"2 (Default)", L"3", L"4"}, st->settings->max_worker_count - 1);
            y += s(34);

            // Max concurrent FFmpeg
            HWND l3 = CreateLabel(hwnd, st->instance, 0, L"Max Concurrent FFmpeg:", st->font);
            MoveWindow(l3, x, y + s(3), lbl_w, s(20), TRUE);
            st->combo_ffmpeg = CreateDropDownList(hwnd, st->instance, 0, st->font);
            MoveWindow(st->combo_ffmpeg, x + lbl_w, y, s(120), s(160), TRUE);
            PopulateComboBox(st->combo_ffmpeg, {L"1", L"2 (Default)", L"3", L"4"}, st->settings->max_concurrent_ffmpeg - 1);
            y += s(34);

            // Temp folder
            HWND l4 = CreateLabel(hwnd, st->instance, 0, L"Temporary Folder:", st->font);
            MoveWindow(l4, x, y + s(3), lbl_w, s(20), TRUE);
            st->edit_temp_dir = CreateEditBox(hwnd, st->instance, 0, st->font);
            MoveWindow(st->edit_temp_dir, x + lbl_w, y, w - lbl_w - browse_w - s(6), row_h, TRUE);
            SetControlText(st->edit_temp_dir, st->settings->temp_directory.wstring());
            st->btn_browse_temp = CreatePushButton(hwnd, st->instance, kIdPrefBrowseTemp, L"Browse...", st->font);
            MoveWindow(st->btn_browse_temp, x + w - browse_w, y, browse_w, row_h, TRUE);
            y += s(34);

            // Cleanup temp files
            st->chk_cleanup_temp = make_chk(L"Clean up temporary files automatically on exit", st->settings->cleanup_temp_files);
            y += s(6);

            // Max download size
            HWND l5 = CreateLabel(hwnd, st->instance, 0, L"Max Direct Download (MB):", st->font);
            MoveWindow(l5, x, y + s(3), lbl_w, s(20), TRUE);
            st->edit_max_dl_mb = CreateEditBox(hwnd, st->instance, 0, st->font, ES_NUMBER);
            MoveWindow(st->edit_max_dl_mb, x + lbl_w, y, s(120), row_h, TRUE);
            SetControlText(st->edit_max_dl_mb, std::to_wstring(st->settings->max_download_mb));
            y += s(44);

            // Save / Cancel
            HWND btn_save = CreatePushButton(hwnd, st->instance, kIdPrefSave, L"&Save", st->font, BS_DEFPUSHBUTTON);
            HWND btn_cancel = CreatePushButton(hwnd, st->instance, kIdPrefCancel, L"&Cancel", st->font);
            MoveWindow(btn_save, x + w - s(196), y, s(94), s(28), TRUE);
            MoveWindow(btn_cancel, x + w - s(94), y, s(94), s(28), TRUE);
            return 0;
        }

        case WM_COMMAND: {
            const WORD id = LOWORD(wparam);
            if (id == kIdPrefBrowseOut) {
                auto dir = ShowSelectFolderDialog(hwnd, GetControlText(st->edit_out_dir));
                if (dir.has_value()) SetControlText(st->edit_out_dir, dir->wstring());
                return 0;
            }
            if (id == kIdPrefBrowseTemp) {
                auto dir = ShowSelectFolderDialog(hwnd, GetControlText(st->edit_temp_dir));
                if (dir.has_value()) SetControlText(st->edit_temp_dir, dir->wstring());
                return 0;
            }
            if (id == kIdPrefSave) {
                st->settings->default_output_dir = TrimWhitespace(GetControlText(st->edit_out_dir));
                st->settings->confirm_before_overwrite = (SendMessageW(st->chk_confirm_overwrite, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings->remember_last_format = (SendMessageW(st->chk_remember_format, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings->remember_last_folder = (SendMessageW(st->chk_remember_folder, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->settings->max_worker_count = GetComboSelectedIndex(st->combo_workers) + 1;
                st->settings->max_concurrent_ffmpeg = GetComboSelectedIndex(st->combo_ffmpeg) + 1;
                st->settings->temp_directory = TrimWhitespace(GetControlText(st->edit_temp_dir));
                st->settings->cleanup_temp_files = (SendMessageW(st->chk_cleanup_temp, BM_GETCHECK, 0, 0) == BST_CHECKED);
                try {
                    st->settings->max_download_mb = std::stoi(GetControlText(st->edit_max_dl_mb));
                } catch (...) {
                    st->settings->max_download_mb = 250;
                }
                st->settings->ClampToSafeBounds();
                st->saved = true;
                st->done = true;
                return 0;
            }
            if (id == kIdPrefCancel) {
                st->done = true;
                return 0;
            }
            break;
        }

        case WM_CTLCOLORSTATIC: {
            HDC hdc = reinterpret_cast<HDC>(wparam);
            SetBkMode(hdc, TRANSPARENT);
            return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_BTNFACE));
        }

        case WM_CLOSE:
            st->done = true;
            return 0;

        case WM_DESTROY:
            if (st->font != nullptr && st->font != GetStockObject(DEFAULT_GUI_FONT)) {
                DeleteObject(st->font);
                st->font = nullptr;
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

// ---------------------- History Modal Window ----------------------

struct HistoryDialogState {
    HistoryRepository* repo = nullptr;
    HINSTANCE instance = nullptr;
    HWND owner = nullptr;
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    bool done = false;
    std::optional<HistoryRecord> reconvert_choice;
    std::vector<HistoryRecord> rows;

    HWND edit_search = nullptr;
    HWND combo_format = nullptr;
    HWND combo_status = nullptr;
    HWND btn_filter = nullptr;
    HWND list_history = nullptr;
    HWND btn_open_folder = nullptr;
    HWND btn_reconvert = nullptr;
    HWND btn_delete = nullptr;
    HWND btn_clear_all = nullptr;
    HWND btn_close = nullptr;
};

constexpr int kIdHistSearchBtn = 3101;
constexpr int kIdHistFormatCombo = 3102;
constexpr int kIdHistStatusCombo = 3103;
constexpr int kIdHistOpenFolder = 3104;
constexpr int kIdHistReconvert = 3105;
constexpr int kIdHistDelete = 3106;
constexpr int kIdHistClearAll = 3107;
constexpr int kIdHistClose = IDCANCEL;

void ReloadHistoryRows(HistoryDialogState* st) {
    HistoryFilter f{};
    f.search_text = GetControlText(st->edit_search);

    static constexpr const wchar_t* kFormats[] = {L"All", L"MP3", L"WAV", L"OGG", L"M4A"};
    const int fi = GetComboSelectedIndex(st->combo_format);
    if (fi >= 0 && fi < 5) f.format_filter = kFormats[fi];

    static constexpr const wchar_t* kStatuses[] = {L"All", L"Completed", L"Failed", L"Cancelled"};
    const int si = GetComboSelectedIndex(st->combo_status);
    if (si >= 0 && si < 4) f.status_filter = kStatuses[si];

    st->rows = st->repo->Query(f);
    ListView_DeleteAllItems(st->list_history);

    for (size_t i = 0; i < st->rows.size(); ++i) {
        const auto& r = st->rows[i];
        const std::wstring in_name = std::filesystem::path(r.input_filename).filename().wstring();
        const std::wstring col0 = FormatEpochLocal(r.completed_timestamp > 0 ? r.completed_timestamp : r.created_timestamp);
        const std::wstring col1 = in_name.empty() ? r.input_filename : in_name;
        const std::wstring col2 = r.profile_summary;
        const std::wstring col3 = r.task_status + (r.output_size_bytes > 0 ? (L" (" + FormatByteSize(r.output_size_bytes) + L")") : L"");
        const std::wstring col4 = !r.output_filename.empty() ? r.output_filename : r.error_summary;
        InsertListViewRow(st->list_history, static_cast<LPARAM>(i), col0, col1, col2, col3, col4);
    }
}

LRESULT CALLBACK HistoryDialogProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    HistoryDialogState* st = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        st = static_cast<HistoryDialogState*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
        st->hwnd = hwnd;
    } else {
        st = reinterpret_cast<HistoryDialogState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }
    if (st == nullptr) {
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    auto layout = [&](int cw, int ch) {
        auto s = [&](int px) { return ScaleForHwnd(hwnd, px); };
        const int pad = s(12);
        const int gap = s(8);
        const int row_h = s(24);
        const int usable = std::max(s(500), cw - pad * 2);

        int x = pad;
        int y = pad;
        const int fmt_w = s(96);
        const int stat_w = s(110);
        const int btn_w = s(84);
        const int search_w = std::max(s(120), usable - fmt_w - stat_w - btn_w - gap * 3);

        MoveWindow(st->edit_search, x, y, search_w, row_h, TRUE);
        x += search_w + gap;
        MoveWindow(st->combo_format, x, y, fmt_w, s(180), TRUE);
        x += fmt_w + gap;
        MoveWindow(st->combo_status, x, y, stat_w, s(180), TRUE);
        x += stat_w + gap;
        MoveWindow(st->btn_filter, x, y, btn_w, row_h, TRUE);

        y += row_h + gap;
        const int btn_row_h = s(28);
        const int list_h = std::max(s(140), ch - y - btn_row_h - pad * 2);
        MoveWindow(st->list_history, pad, y, usable, list_h, TRUE);

        y += list_h + pad;
        int bx = pad;
        MoveWindow(st->btn_open_folder, bx, y, s(134), btn_row_h, TRUE); bx += s(134) + gap;
        MoveWindow(st->btn_reconvert, bx, y, s(180), btn_row_h, TRUE); bx += s(180) + gap;
        MoveWindow(st->btn_delete, bx, y, s(110), btn_row_h, TRUE); bx += s(110) + gap;
        MoveWindow(st->btn_clear_all, bx, y, s(106), btn_row_h, TRUE);
        MoveWindow(st->btn_close, pad + usable - s(86), y, s(86), btn_row_h, TRUE);
    };

    switch (msg) {
        case WM_CREATE: {
            st->font = CreateDialogUiFont(hwnd);
            auto s = [&](int px) { return ScaleForHwnd(hwnd, px); };

            st->edit_search = CreateEditBox(hwnd, st->instance, 0, st->font);
            SendMessageW(st->edit_search, EM_SETCUEBANNER, FALSE, reinterpret_cast<LPARAM>(L"Search filename or error..."));
            st->combo_format = CreateDropDownList(hwnd, st->instance, kIdHistFormatCombo, st->font);
            PopulateComboBox(st->combo_format, {L"All Formats", L"MP3", L"WAV", L"OGG", L"M4A"}, 0);
            st->combo_status = CreateDropDownList(hwnd, st->instance, kIdHistStatusCombo, st->font);
            PopulateComboBox(st->combo_status, {L"All Statuses", L"Completed", L"Failed", L"Cancelled"}, 0);
            st->btn_filter = CreatePushButton(hwnd, st->instance, kIdHistSearchBtn, L"&Search", st->font, BS_DEFPUSHBUTTON);

            st->list_history = CreateQueueListView(hwnd, st->instance, 0, st->font);
            AddListViewColumn(st->list_history, 0, L"Completed", s(120));
            AddListViewColumn(st->list_history, 1, L"Input File", s(180));
            AddListViewColumn(st->list_history, 2, L"Profile", s(160));
            AddListViewColumn(st->list_history, 3, L"Status", s(130));
            AddListViewColumn(st->list_history, 4, L"Output / Error", s(260));

            st->btn_open_folder = CreatePushButton(hwnd, st->instance, kIdHistOpenFolder, L"&Open Output Folder", st->font);
            st->btn_reconvert = CreatePushButton(hwnd, st->instance, kIdHistReconvert, L"&Reconvert Saved Settings", st->font);
            st->btn_delete = CreatePushButton(hwnd, st->instance, kIdHistDelete, L"&Delete Record", st->font);
            st->btn_clear_all = CreatePushButton(hwnd, st->instance, kIdHistClearAll, L"Clear &History", st->font);
            st->btn_close = CreatePushButton(hwnd, st->instance, kIdHistClose, L"&Close", st->font);

            RECT rc{};
            GetClientRect(hwnd, &rc);
            layout(rc.right - rc.left, rc.bottom - rc.top);
            ReloadHistoryRows(st);
            return 0;
        }

        case WM_SIZE:
            layout(LOWORD(lparam), HIWORD(lparam));
            return 0;

        case WM_COMMAND: {
            const WORD id = LOWORD(wparam);
            const WORD code = HIWORD(wparam);
            if (id == kIdHistSearchBtn ||
                ((id == kIdHistFormatCombo || id == kIdHistStatusCombo) && code == CBN_SELCHANGE)) {
                ReloadHistoryRows(st);
                return 0;
            }
            if (id == kIdHistOpenFolder) {
                const int row = GetSelectedListViewRow(st->list_history);
                if (row >= 0 && static_cast<size_t>(row) < st->rows.size()) {
                    const auto& rec = st->rows[static_cast<size_t>(row)];
                    std::filesystem::path target = !rec.output_filename.empty()
                        ? std::filesystem::path(rec.output_filename).parent_path()
                        : std::filesystem::path(rec.input_filename).parent_path();
                    if (!OpenFolderInExplorer(hwnd, target)) {
                        MessageBoxW(hwnd, L"Output folder is no longer available.", L"Conversion History", MB_OK | MB_ICONWARNING);
                    }
                }
                return 0;
            }
            if (id == kIdHistReconvert) {
                const int row = GetSelectedListViewRow(st->list_history);
                if (row >= 0 && static_cast<size_t>(row) < st->rows.size()) {
                    st->reconvert_choice = st->rows[static_cast<size_t>(row)];
                    st->done = true;
                }
                return 0;
            }
            if (id == kIdHistDelete) {
                const int row = GetSelectedListViewRow(st->list_history);
                if (row >= 0 && static_cast<size_t>(row) < st->rows.size()) {
                    st->repo->DeleteById(st->rows[static_cast<size_t>(row)].id);
                    ReloadHistoryRows(st);
                }
                return 0;
            }
            if (id == kIdHistClearAll) {
                const int ans = MessageBoxW(
                    hwnd,
                    L"Delete all conversion history records?\n(Your media files on disk will NOT be deleted.)",
                    L"Clear History",
                    MB_YESNO | MB_ICONQUESTION);
                if (ans == IDYES) {
                    st->repo->DeleteAll();
                    ReloadHistoryRows(st);
                }
                return 0;
            }
            if (id == kIdHistClose) {
                st->done = true;
                return 0;
            }
            break;
        }

        case WM_CLOSE:
            st->done = true;
            return 0;

        case WM_DESTROY:
            if (st->font != nullptr && st->font != GetStockObject(DEFAULT_GUI_FONT)) {
                DeleteObject(st->font);
                st->font = nullptr;
            }
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace

std::vector<std::filesystem::path> ShowOpenMediaFilesDialog(HWND owner,
                                                            const std::filesystem::path& initial_dir) {
    std::vector<std::filesystem::path> results;

    IFileOpenDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        return results;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }

    static constexpr COMDLG_FILTERSPEC kFilters[] = {
        {L"Audio & Video Media Files",
         L"*.mp3;*.wav;*.ogg;*.oga;*.flac;*.m4a;*.aac;*.wma;*.opus;*.aiff;*.aif;*.mp4;*.mkv;*.mov;*.avi;*.webm;*.wmv;*.m4v;*.ts"},
        {L"Audio Files", L"*.mp3;*.wav;*.ogg;*.oga;*.flac;*.m4a;*.aac;*.wma;*.opus;*.aiff;*.aif"},
        {L"Video Files", L"*.mp4;*.mkv;*.mov;*.avi;*.webm;*.wmv;*.m4v;*.ts"},
        {L"All Files (*.*)", L"*.*"}
    };
    dialog->SetFileTypes(ARRAYSIZE(kFilters), kFilters);
    dialog->SetFileTypeIndex(1);
    dialog->SetTitle(L"Select Media File(s) to Convert");
    SetDialogInitialFolder(dialog, initial_dir);

    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItemArray* items = nullptr;
        if (SUCCEEDED(dialog->GetResults(&items)) && items != nullptr) {
            DWORD count = 0;
            if (SUCCEEDED(items->GetCount(&count))) {
                results.reserve(count);
                for (DWORD i = 0; i < count; ++i) {
                    IShellItem* item = nullptr;
                    if (SUCCEEDED(items->GetItemAt(i, &item)) && item != nullptr) {
                        PWSTR path = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                            results.emplace_back(path);
                            CoTaskMemFree(path);
                        }
                        item->Release();
                    }
                }
            }
            items->Release();
        }
    }

    dialog->Release();
    return results;
}

std::optional<std::filesystem::path> ShowSelectFolderDialog(HWND owner,
                                                            const std::filesystem::path& initial_dir) {
    IFileDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog));
    if (FAILED(hr) || dialog == nullptr) {
        return std::nullopt;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST | FOS_FORCEFILESYSTEM);
    }
    dialog->SetTitle(L"Select Output Directory");
    SetDialogInitialFolder(dialog, initial_dir);

    std::optional<std::filesystem::path> chosen;
    if (SUCCEEDED(dialog->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->GetResult(&item)) && item != nullptr) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path != nullptr) {
                chosen = std::filesystem::path(path);
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }

    dialog->Release();
    return chosen;
}

std::wstring ReadClipboardText(HWND owner) {
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT)) {
        return {};
    }
    if (!OpenClipboard(owner)) {
        return {};
    }
    std::wstring result;
    HANDLE data = GetClipboardData(CF_UNICODETEXT);
    if (data != nullptr) {
        const auto* ptr = static_cast<const wchar_t*>(GlobalLock(data));
        if (ptr != nullptr) {
            result.assign(ptr);
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return result;
}

bool OpenFolderInExplorer(HWND owner, const std::filesystem::path& folder) {
    std::error_code ec;
    if (folder.empty()) return false;
    if (!std::filesystem::exists(folder, ec)) {
        std::filesystem::create_directories(folder, ec);
    }
    if (!std::filesystem::is_directory(folder, ec)) {
        return false;
    }
    const auto res = reinterpret_cast<INT_PTR>(
        ShellExecuteW(owner, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    return res > 32;
}

bool ShowPreferencesDialog(HWND owner, HINSTANCE instance, AppSettings& settings) {
    static constexpr wchar_t kPrefsClass[] = L"SonicLitePreferencesDialog";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &PrefsDialogProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kPrefsClass;
    RegisterClassExW(&wc);

    PrefsDialogState st{};
    st.settings = &settings;
    st.instance = instance;
    st.owner = owner;

    const int w = ScaleForHwnd(owner, 540);
    const int h = ScaleForHwnd(owner, 405);
    RECT owner_rc{};
    GetWindowRect(owner, &owner_rc);
    const int x = owner_rc.left + ((owner_rc.right - owner_rc.left) - w) / 2;
    const int y = owner_rc.top + ((owner_rc.bottom - owner_rc.top) - h) / 2;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kPrefsClass,
        L"Preferences — SonicLite Converter",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        x, y, w, h,
        owner, nullptr, instance, &st);
    if (dlg == nullptr) {
        return false;
    }

    RunModalWindowLoop(owner, dlg, st.done);
    return st.saved;
}

std::optional<HistoryRecord> ShowHistoryDialog(HWND owner, HINSTANCE instance, HistoryRepository& repo) {
    static constexpr wchar_t kHistClass[] = L"SonicLiteHistoryDialog";
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &HistoryDialogProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = kHistClass;
    RegisterClassExW(&wc);

    HistoryDialogState st{};
    st.repo = &repo;
    st.instance = instance;
    st.owner = owner;

    const int w = ScaleForHwnd(owner, 860);
    const int h = ScaleForHwnd(owner, 500);
    RECT owner_rc{};
    GetWindowRect(owner, &owner_rc);
    const int x = owner_rc.left + ((owner_rc.right - owner_rc.left) - w) / 2;
    const int y = owner_rc.top + ((owner_rc.bottom - owner_rc.top) - h) / 2;

    HWND dlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME,
        kHistClass,
        L"Conversion History — SonicLite Converter",
        WS_OVERLAPPEDWINDOW | WS_POPUP,
        x, y, w, h,
        owner, nullptr, instance, &st);
    if (dlg == nullptr) {
        return std::nullopt;
    }

    RunModalWindowLoop(owner, dlg, st.done);
    return st.reconvert_choice;
}

void ShowDiagnosticsDialog(HWND owner,
                           const FfmpegDiagnostics& diag,
                           bool db_open,
                           const std::filesystem::path& db_path,
                           const std::filesystem::path& log_path) {
    const auto& info = GetBuildInfo();
    std::wostringstream oss;
    oss << L"SonicLite Converter " << info.version << L" (" << info.architecture << L")\n"
        << L"Compiler: " << info.compiler << L" (" << info.build_type << L") | Target OS: " << info.min_windows << L"\n\n";

    oss << L"FFmpeg Binary: " << (diag.ffmpeg_found ? diag.ffmpeg_path.wstring() : L"NOT FOUND") << L"\n";
    oss << L"FFprobe Binary: " << (diag.ffprobe_found ? diag.ffprobe_path.wstring() : L"NOT FOUND") << L"\n";
    if (!diag.version_line.empty()) {
        oss << L"FFmpeg Version: " << diag.version_line << L"\n";
    }
    if (!diag.license_summary.empty()) {
        oss << L"FFmpeg License: " << diag.license_summary << L"\n";
    }

    oss << L"\nRequired Encoders:\n";
    for (const wchar_t* enc : {L"libmp3lame", L"pcm_s16le", L"pcm_s24le", L"pcm_f32le", L"libvorbis", L"aac"}) {
        oss << L"  - " << enc << L": " << (diag.HasEncoder(enc) ? L"Available" : L"UNAVAILABLE") << L"\n";
    }

    oss << L"\nSQLite Database: " << (db_open ? L"Connected" : L"Unavailable (using fallback defaults)")
        << L"\n  Path: " << db_path.wstring()
        << L"\nDiagnostic Log:\n  Path: " << log_path.wstring();

    MessageBoxW(owner, oss.str().c_str(), L"System & FFmpeg Diagnostics", MB_OK | MB_ICONINFORMATION);
}

void ShowAboutDialog(HWND owner, const std::wstring& extra_diagnostics) {
    const auto& info = GetBuildInfo();
    std::wstring body = L"SonicLite Converter ";
    body += info.version;
    body += L"\nSmall. Fast. Efficient.\n\n";
    body += L"Native Windows C++20 / Win32 audio converter.\n";
    body += L"Supports MP3, WAV (PCM), OGG Vorbis, and M4A (AAC).\n\n";
    body += L"Architecture: ";
    body += info.architecture;
    body += L"\nCompiler: ";
    body += info.compiler;
    body += L" (";
    body += info.build_type;
    body += L")\nMinimum OS: ";
    body += info.min_windows;

    if (!extra_diagnostics.empty()) {
        body += L"\n\n";
        body += extra_diagnostics;
    }

    MessageBoxW(owner, body.c_str(), L"About SonicLite Converter", MB_OK | MB_ICONINFORMATION);
}

void ShowQuickHelpDialog(HWND owner) {
    const wchar_t* text =
        L"SonicLite Converter — Quick Guide\n\n"
        L"1. Select Input:\n"
        L"   - Click 'Browse File...' (or drag and drop files onto the window) to choose local audio/video files.\n"
        L"   - Or paste an authorized direct media URL (http:// or https://).\n"
        L"   - Note: YouTube URLs are recognized for policy guidance only; direct YouTube stream extraction is not supported.\n\n"
        L"2. Configure Output:\n"
        L"   - Choose format: MP3, WAV, OGG Vorbis, or M4A (AAC).\n"
        L"   - Choose a quality preset or customize bitrate / PCM bit depth / Vorbis quality, sample rate, and channels.\n"
        L"   - Note: Upsampling does not restore quality beyond the original recording.\n\n"
        L"3. Convert & Manage Queue:\n"
        L"   - Click 'Start Conversion' to queue and process tasks concurrently (1-4 workers in Settings > Preferences).\n"
        L"   - Use 'Cancel Task' to stop an active conversion cleanly and delete partial temp files.\n"
        L"   - Note: Pausing active FFmpeg subprocesses is intentionally not offered to prevent corrupted outputs.";
    MessageBoxW(owner, text, L"SonicLite Converter — User Guide", MB_OK | MB_ICONINFORMATION);
}

} // namespace soniclite::gui
