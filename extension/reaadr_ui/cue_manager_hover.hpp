#pragma once

#include "cue_manager_ui_contract.hpp"
#include "cue_manager_window.hpp"

#ifdef _WIN32
#include "win32_utf8.hpp"
#endif

#include <algorithm>
#include <chrono>
#include <initializer_list>
#include <utility>

namespace reaadr::ui {

class CueManagerHover {
public:
  struct Action {
    int control_id;
    const char* key;
  };

  void dismiss(HWND popup)
  {
    if (visible_) ShowWindow(popup, SW_HIDE);
    visible_ = false;
    target_ = {};
  }

  void update(HWND window, HWND table, HWND popup, const core::ManagerViewModel& view,
              bool editing, std::initializer_list<Action> actions)
  {
    if (!popup) return;
    const auto& prefs = view.preferences;
    if (editing || !IsWindowVisible(table) || (!prefs.hover_preview && !prefs.tooltips)) {
      dismiss(popup);
      return;
    }

    POINT pointer{};
    GetCursorPos(&pointer);
    const HWND hit = WindowFromPoint(pointer);
    if (hit == popup || (hit && IsChild(popup, hit))) {
      // Keep a long preview open while the user scrolls its read-only text.
      if (visible_ && target_.preview && prefs.hover_preview) return;
      dismiss(popup);
      return;
    }

    Target candidate;
    if (hit == table || (hit && IsChild(table, hit))) {
      candidate = table_target(table, pointer, view);
    } else if (prefs.tooltips && hit) {
      for (const auto& action : actions) {
        if (GetDlgItem(window, action.control_id) != hit) continue;
        for (const auto& entry : core::cue_manager_actions()) {
          if (entry.key == action.key) {
            candidate = {hit, -1, -1, entry.hint, false};
            break;
          }
        }
        break;
      }
    }

    if (candidate.text.empty()) {
      dismiss(popup);
      return;
    }
    const auto now = Clock::now();
    if (!(candidate == target_)) {
      dismiss(popup);
      target_ = std::move(candidate);
      started_ = now;
      return;
    }
    const auto delay = target_.preview ? std::chrono::milliseconds(250) : std::chrono::seconds(2);
    if (!visible_ && now - started_ >= delay) show(window, popup, pointer);
  }

private:
  using Clock = std::chrono::steady_clock;
  struct Target {
    HWND control = nullptr;
    int row = -1;
    int column = -1;
    std::string text;
    bool preview = false;

    bool operator==(const Target& other) const
    {
      return control == other.control && row == other.row && column == other.column &&
        text == other.text && preview == other.preview;
    }
  };

  static void measure(HWND control, const std::string& text, RECT& bounds, UINT flags)
  {
    HDC dc = GetDC(control);
    if (!dc) return;
#ifdef _WIN32
    const auto font = reinterpret_cast<HFONT>(SendMessageW(control, WM_GETFONT, 0, 0));
    const auto previous = font ? SelectObject(dc, font) : nullptr;
    const auto wide = win32::utf8_to_wide(text);
    DrawTextW(dc, wide.c_str(), -1, &bounds, flags | DT_CALCRECT | DT_NOPREFIX);
    if (previous) SelectObject(dc, previous);
#else
    DrawText(dc, text.c_str(), -1, &bounds, flags | DT_CALCRECT | DT_NOPREFIX);
#endif
    ReleaseDC(control, dc);
  }

  static bool clipped(HWND table, const LVHITTESTINFO& cell, const std::string& text)
  {
    if (text.find_first_of("\r\n") != std::string::npos) return true;
    RECT bounds{}, viewport{}, measured{};
    if (!ListView_GetSubItemRect(table, cell.iItem, cell.iSubItem, LVIR_BOUNDS, &bounds))
      return false;
    POINT left{bounds.left, bounds.top}, right{bounds.right, bounds.bottom};
    ClientToScreen(table, &left);
    ClientToScreen(table, &right);
    GetWindowRect(table, &viewport);
    measure(table, text, measured, DT_SINGLELINE);
    const auto visible_width = (std::min)(right.x, viewport.right) -
      (std::max)(left.x, viewport.left);
    return visible_width > 0 && measured.right - measured.left + 8 > visible_width;
  }

  static Target table_target(HWND table, POINT pointer, const core::ManagerViewModel& view)
  {
    LVHITTESTINFO cell{};
    cell.pt = pointer;
    ScreenToClient(table, &cell.pt);
    ListView_SubItemHitTest(table, &cell);
    const auto& columns = core::cue_manager_columns();
    if (cell.iItem < 0 || static_cast<std::size_t>(cell.iItem) >= view.cues.rows.size() ||
        cell.iSubItem < 0 || static_cast<std::size_t>(cell.iSubItem) >= columns.size())
      return {};

    const auto& column = columns[cell.iSubItem];
    const auto& row = view.cues.rows[cell.iItem];
    if (view.preferences.hover_preview && (column.key == "line" || column.key == "notes")) {
      const auto& text = column.key == "line" ? row.dialogue : row.notes;
      if (!text.empty() && clipped(table, cell, text))
        return {table, cell.iItem, cell.iSubItem, text, true};
    }

    if (view.canonical() && view.preferences.tooltips && column.editable) {
      const auto label = column.key == "line" ? std::string("dialogue") : column.label;
      return {table, cell.iItem, cell.iSubItem, "Double-click to edit " + label + ".", false};
    }
    return {};
  }

  void show(HWND window, HWND popup, POINT pointer)
  {
    RECT client{};
    GetClientRect(window, &client);
    const int available_width = static_cast<int>(client.right - client.left) - 12;
    const int available_height = static_cast<int>(client.bottom - client.top) - 12;
    if (available_width < 40 || available_height < 30) return;

    RECT unwrapped{};
    measure(popup, target_.text, unwrapped, DT_SINGLELINE);
    const int width = (std::min)(available_width, std::clamp(
      static_cast<int>(unwrapped.right - unwrapped.left) + 32, 120, target_.preview ? 420 : 280));
    const int text_width = width - 30;
#ifdef _WIN32
    RECT wrapped{0, 0, text_width, available_height};
    measure(popup, target_.text, wrapped, DT_WORDBREAK);
    const int text_height = wrapped.bottom - wrapped.top;
#else
    // SWELL's measurement path can ignore word wrapping. Leave an extra line
    // when text wraps and let the native multiline control handle long text.
    const int linear_width = unwrapped.right - unwrapped.left;
    const int lines = (std::max)(1, (linear_width + text_width - 1) / text_width);
    const auto newlines = std::count(target_.text.begin(), target_.text.end(), '\n');
    const int text_height = (lines + static_cast<int>(newlines) + (lines > 1)) *
      (std::max)(12, static_cast<int>(unwrapped.bottom - unwrapped.top));
#endif
    const int height = (std::min)(available_height, std::clamp(
      text_height + 16, 30, target_.preview ? 380 : 100));
    ScreenToClient(window, &pointer);
    const int x = std::clamp(static_cast<int>(pointer.x) + 12, 6, available_width + 6 - width);
    const int below = static_cast<int>(pointer.y) + 15;
    const int y = below + height <= available_height + 6 ? below :
      (std::max)(6, static_cast<int>(pointer.y) - height - 6);
#ifdef _WIN32
    SetWindowTextW(popup, win32::utf8_to_wide(target_.text).c_str());
#else
    SetWindowText(popup, target_.text.c_str());
#endif
    SetWindowPos(popup, HWND_TOP, x, y, width, height, SWP_NOACTIVATE);
    ShowWindow(popup, SW_SHOW);
    visible_ = true;
  }

  Target target_;
  Clock::time_point started_{};
  bool visible_ = false;
};

} // namespace reaadr::ui
