#pragma once

#include "cue_manager_window.hpp"

#ifdef _WIN32
#include "win32_utf8.hpp"
#endif

#include <algorithm>

namespace reaadr::ui {

// The panel reads the actual list-view widths, including manual header resizes.
class CueManagerColumns {
public:
  static constexpr int kChoice = 48400, kLess = 48401, kMore = 48402,
    kWidth = 48403, kReset = 48404;

  bool expanded() const { return expanded_; }

  void initialize(HWND window)
  {
    expanded_ = false;
    for (const auto& column : core::cue_manager_columns()) {
#ifdef _WIN32
      const auto label = win32::utf8_to_wide(column.label);
      SendDlgItemMessageW(window, kChoice, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
#else
      SendDlgItemMessage(window, kChoice, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(column.label.c_str()));
#endif
    }
    SendDlgItemMessage(window, kChoice, CB_SETCURSEL, 0, 0);
  }

  void layout(HWND window, int toggle, int y, int width, bool visible = true) const
  {
    const int inset = 8;
    const int choice_width = (std::max)(60, (std::min)(152, width - 208));
    const int ids[] = {kChoice, kLess, kWidth, kMore, kReset};
    const int widths[] = {choice_width, 26, 34, 26, 90};
    int x = inset;
    for (int i = 0; i < 5; ++i) {
      HWND control = GetDlgItem(window, ids[i]);
#ifdef _WIN32
      const int height = i == 0 ? 140 : 22;
#else
      const int height = 22;
#endif
      SetWindowPos(control, nullptr, x, y, widths[i], height,
                   SWP_NOZORDER | SWP_NOACTIVATE);
      ShowWindow(control, expanded_ && visible ? SW_SHOW : SW_HIDE);
      x += widths[i] + 4;
    }
#ifdef _WIN32
    SetDlgItemTextW(window, toggle, expanded_ ? L"Hide Columns" : L"Columns");
#else
    SetDlgItemText(window, toggle, expanded_ ? "Hide Columns" : "Columns");
#endif
  }

  void toggle() { expanded_ = !expanded_; }

  bool command(HWND window, HWND table, int id) const
  {
    if (id != kChoice && id != kLess && id != kMore && id != kReset) return false;
    const auto& columns = core::cue_manager_columns();
    if (id == kReset) {
      for (std::size_t i = 0; i < columns.size(); ++i)
        ListView_SetColumnWidth(table, static_cast<int>(i), columns[i].width);
    }
    const auto index = static_cast<int>(SendDlgItemMessage(window, kChoice, CB_GETCURSEL, 0, 0));
    if (index < 0 || static_cast<std::size_t>(index) >= columns.size()) return true;
    if (id == kLess || id == kMore)
      ListView_SetColumnWidth(table, index, core::adjust_cue_manager_column_width(
        ListView_GetColumnWidth(table, index), id == kMore));
    update_width(window, table);
    return true;
  }

  void update_width(HWND window, HWND table) const
  {
    if (!expanded_) return;
    const auto index = static_cast<int>(SendDlgItemMessage(window, kChoice, CB_GETCURSEL, 0, 0));
    if (index < 0) return;
#ifdef _WIN32
    SetDlgItemTextW(window, kWidth, std::to_wstring(ListView_GetColumnWidth(table, index)).c_str());
#else
    SetDlgItemText(window, kWidth, std::to_string(ListView_GetColumnWidth(table, index)).c_str());
#endif
  }
private:
  bool expanded_ = false;
};

} // namespace reaadr::ui
