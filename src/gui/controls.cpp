#include "gui/controls.h"

namespace soniclite::gui {

namespace {

void ApplyFont(HWND hwnd, HFONT font) {
    if (hwnd != nullptr && font != nullptr) {
        SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
}

} // namespace

HWND CreateGroupBox(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font) {
    HWND hwnd = CreateWindowExW(
        0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | BS_GROUPBOX,
        0, 0, 100, 100, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ApplyFont(hwnd, font);
    return hwnd;
}

HWND CreateLabel(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font, DWORD extra_style) {
    HWND hwnd = CreateWindowExW(
        0, L"STATIC", text,
        WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX | extra_style,
        0, 0, 100, 20, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ApplyFont(hwnd, font);
    return hwnd;
}

HWND CreateEditBox(HWND parent, HINSTANCE instance, int id, HFONT font, DWORD extra_style) {
    HWND hwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, L"EDIT", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | extra_style,
        0, 0, 200, 24, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ApplyFont(hwnd, font);
    return hwnd;
}

HWND CreatePushButton(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font, DWORD extra_style) {
    HWND hwnd = CreateWindowExW(
        0, L"BUTTON", text,
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON | extra_style,
        0, 0, 100, 26, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ApplyFont(hwnd, font);
    return hwnd;
}

HWND CreateDropDownList(HWND parent, HINSTANCE instance, int id, HFONT font) {
    HWND hwnd = CreateWindowExW(
        0, L"COMBOBOX", L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
        0, 0, 140, 220, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ApplyFont(hwnd, font);
    return hwnd;
}

HWND CreateProgressBarControl(HWND parent, HINSTANCE instance, int id) {
    HWND hwnd = CreateWindowExW(
        0, PROGRESS_CLASSW, L"",
        WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
        0, 0, 200, 20, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    SendMessageW(hwnd, PBM_SETRANGE32, 0, 100);
    SendMessageW(hwnd, PBM_SETPOS, 0, 0);
    return hwnd;
}

HWND CreateQueueListView(HWND parent, HINSTANCE instance, int id, HFONT font) {
    HWND hwnd = CreateWindowExW(
        WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL,
        0, 0, 400, 200, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    ListView_SetExtendedListViewStyle(
        hwnd, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);
    ApplyFont(hwnd, font);
    return hwnd;
}

void SetControlText(HWND control, std::wstring_view text) {
    if (control == nullptr) {
        return;
    }
    std::wstring owned(text);
    SetWindowTextW(control, owned.c_str());
}

std::wstring GetControlText(HWND control) {
    if (control == nullptr) {
        return {};
    }
    const int len = GetWindowTextLengthW(control);
    if (len <= 0) {
        return {};
    }
    std::wstring text(static_cast<size_t>(len) + 1, L'\0');
    const int copied = GetWindowTextW(control, text.data(), len + 1);
    text.resize(static_cast<size_t>(copied));
    return text;
}

void PopulateComboBox(HWND combo, const std::vector<std::wstring>& items, int selected_index) {
    if (combo == nullptr) {
        return;
    }
    SendMessageW(combo, CB_RESETCONTENT, 0, 0);
    for (const auto& item : items) {
        SendMessageW(combo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(item.c_str()));
    }
    if (!items.empty()) {
        if (selected_index < 0 || selected_index >= static_cast<int>(items.size())) {
            selected_index = 0;
        }
        SendMessageW(combo, CB_SETCURSEL, static_cast<WPARAM>(selected_index), 0);
    }
}

int GetComboSelectedIndex(HWND combo) {
    if (combo == nullptr) {
        return -1;
    }
    return static_cast<int>(SendMessageW(combo, CB_GETCURSEL, 0, 0));
}

void AddListViewColumn(HWND list_view, int index, const wchar_t* title, int width_px) {
    LVCOLUMNW col{};
    col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    col.cx = width_px;
    col.pszText = const_cast<LPWSTR>(title);
    col.iSubItem = index;
    ListView_InsertColumn(list_view, index, &col);
}

int InsertListViewRow(HWND list_view,
                      LPARAM item_data,
                      const std::wstring& col0,
                      const std::wstring& col1,
                      const std::wstring& col2,
                      const std::wstring& col3,
                      const std::wstring& col4) {
    const int count = ListView_GetItemCount(list_view);
    LVITEMW item{};
    item.mask = LVIF_TEXT | LVIF_PARAM;
    item.iItem = count;
    item.iSubItem = 0;
    item.pszText = const_cast<LPWSTR>(col0.c_str());
    item.lParam = item_data;
    const int row = ListView_InsertItem(list_view, &item);
    if (row >= 0) {
        UpdateListViewSubItem(list_view, row, 1, col1);
        UpdateListViewSubItem(list_view, row, 2, col2);
        UpdateListViewSubItem(list_view, row, 3, col3);
        UpdateListViewSubItem(list_view, row, 4, col4);
    }
    return row;
}

void UpdateListViewSubItem(HWND list_view, int row, int col, const std::wstring& text) {
    if (list_view == nullptr || row < 0) {
        return;
    }
    LVITEMW item{};
    item.iSubItem = col;
    item.pszText = const_cast<LPWSTR>(text.c_str());
    SendMessageW(list_view, LVM_SETITEMTEXTW, static_cast<WPARAM>(row), reinterpret_cast<LPARAM>(&item));
}

int FindListViewRowByData(HWND list_view, LPARAM item_data) {
    if (list_view == nullptr) {
        return -1;
    }
    const int count = ListView_GetItemCount(list_view);
    for (int i = 0; i < count; ++i) {
        if (GetListViewRowData(list_view, i) == item_data) {
            return i;
        }
    }
    return -1;
}

int GetSelectedListViewRow(HWND list_view) {
    if (list_view == nullptr) {
        return -1;
    }
    return ListView_GetNextItem(list_view, -1, LVNI_SELECTED);
}

LPARAM GetListViewRowData(HWND list_view, int row) {
    if (list_view == nullptr || row < 0) {
        return 0;
    }
    LVITEMW item{};
    item.mask = LVIF_PARAM;
    item.iItem = row;
    if (ListView_GetItem(list_view, &item)) {
        return item.lParam;
    }
    return 0;
}

} // namespace soniclite::gui
