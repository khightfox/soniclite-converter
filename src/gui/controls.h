#pragma once

#include <windows.h>
#include <commctrl.h>

#include <string>
#include <string_view>
#include <vector>

namespace soniclite::gui {

HWND CreateGroupBox(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font);
HWND CreateLabel(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font, DWORD extra_style = 0);
HWND CreateEditBox(HWND parent, HINSTANCE instance, int id, HFONT font, DWORD extra_style = 0);
HWND CreatePushButton(HWND parent, HINSTANCE instance, int id, const wchar_t* text, HFONT font, DWORD extra_style = 0);
HWND CreateDropDownList(HWND parent, HINSTANCE instance, int id, HFONT font);
HWND CreateProgressBarControl(HWND parent, HINSTANCE instance, int id);
HWND CreateQueueListView(HWND parent, HINSTANCE instance, int id, HFONT font);

void SetControlText(HWND control, std::wstring_view text);
std::wstring GetControlText(HWND control);

void PopulateComboBox(HWND combo, const std::vector<std::wstring>& items, int selected_index = 0);
int GetComboSelectedIndex(HWND combo);

void AddListViewColumn(HWND list_view, int index, const wchar_t* title, int width_px);
int InsertListViewRow(HWND list_view,
                      LPARAM item_data,
                      const std::wstring& col0,
                      const std::wstring& col1,
                      const std::wstring& col2,
                      const std::wstring& col3,
                      const std::wstring& col4);
void UpdateListViewSubItem(HWND list_view, int row, int col, const std::wstring& text);
int FindListViewRowByData(HWND list_view, LPARAM item_data);
int GetSelectedListViewRow(HWND list_view);
LPARAM GetListViewRowData(HWND list_view, int row);

} // namespace soniclite::gui
