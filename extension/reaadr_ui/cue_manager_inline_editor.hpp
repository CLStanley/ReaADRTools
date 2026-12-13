#pragma once

#include "cue_manager_ui_contract.hpp"
#include "reaadr_ui.hpp"
#include "cue_manager_window.hpp"
#include "reaadr_core/domain_utils.hpp"

#ifdef _WIN32
#include "win32_utf8.hpp"
#endif

#include <algorithm>

namespace reaadr::ui {

// A sibling edit control overlays the cell. The draft carries its cue key and
// revision so a row reorder or external renumber cannot redirect a commit.
class CueManagerInlineEditor {
public:
  static constexpr UINT kCommitMessage = WM_USER + 191;
  static constexpr UINT kCancelMessage = WM_USER + 192;
  static constexpr UINT kNavigateMessage = WM_USER + 193;

  // REAPER routes accelerators before native controls consume Enter and Escape.
  bool handle_key(HWND window, HWND table, const MSG& message, CueManagerController& controller)
  {
    if (message.message != WM_KEYDOWN) return false;
    const bool arrow = message.wParam == VK_UP || message.wParam == VK_DOWN;
    const HWND focus = GetFocus();
    if (arrow && (focused() || focus == table)) {
      PostMessage(window, kNavigateMessage, message.wParam == VK_DOWN, 0);
      return true;
    }
    if (focused()) {
      if (message.wParam == VK_RETURN || message.wParam == VK_ESCAPE) {
        PostMessage(window, message.wParam == VK_RETURN ? kCommitMessage : kCancelMessage, 0, 0);
        return true;
      }
      return false;
    }
    if (focus != table && focus != window) return false;
    if (message.wParam == VK_SPACE) return controller.toggle_transport();
    if (message.wParam == VK_ESCAPE) {
      PostMessage(window, WM_CLOSE, 0, 0);
      return true;
    }
    return false;
  }

  bool active() const { return control_ != nullptr; }
  bool focused() const { return active() && GetFocus() == control_; }

  void refocus() const { if (active()) SetFocus(control_); }

  void cancel()
  {
    HWND control = control_;
    control_ = nullptr;
    if (control) ShowWindow(control, SW_HIDE);
  }

  bool finish(CueManagerController& controller, std::string& error)
  {
    if (!active()) return false;
#ifdef _WIN32
    const std::string value = win32::get_window_text_utf8(control_);
#else
    const std::string value = read_control_text(GetWindowTextLength(control_), [&](char* text, int capacity) {
      GetWindowText(control_, text, capacity);
    });
#endif
    if (value == original_) {
      cancel();
      return false;
    }
    if (!controller.edit_cell(key_, revision_, column_, value, error)) return false;
    cancel();
    return true;
  }

  bool begin(HWND window, HWND table, HWND edit, int index, int subitem,
             double frame_rate, CueManagerController& controller, std::string& error)
  {
    const auto& columns = core::cue_manager_columns();
    const auto& rows = controller.view().cues.rows;
    if (index < 0 || static_cast<std::size_t>(index) >= rows.size() ||
        subitem < 0 || static_cast<std::size_t>(subitem) >= columns.size() ||
        !columns[subitem].editable)
      return false;

    const auto& row = rows[index];
    key_ = row.cue_key;
    revision_ = controller.view().revision;
    column_ = columns[subitem].key;
    if (column_ == "id") original_ = row.cue_key;
    else if (column_ == "character") original_ = row.character;
    else if (column_ == "line") original_ = row.dialogue;
    else if (column_ == "notes") original_ = row.notes;
    else if (column_ == "status") original_ = row.status;
    else if (column_ == "cue_type") original_ = row.cue_type;
    else {
      original_ = column_ == "start_time" ? row.start_time : row.end_time;
      const auto time = core::parse_timecode(original_, frame_rate);
      if (time) original_ = core::format_timecode(*time.seconds, frame_rate);
    }

    RECT bounds{};
    if (!ListView_GetSubItemRect(table, index, subitem, LVIR_BOUNDS, &bounds)) return false;
    if (subitem == 0) {
      // Some list views return the full row for the first subitem.
      bounds.right = bounds.left + ListView_GetColumnWidth(table, 0);
    }
    POINT origin{bounds.left, bounds.top};
    POINT corner{bounds.right, bounds.bottom};
    ClientToScreen(table, &origin);
    ClientToScreen(table, &corner);

    if (column_ == "status" || column_ == "cue_type") {
      const auto& choices = column_ == "status"
        ? core::cue_manager_status_choices() : core::cue_manager_type_choices();
      HMENU menu = CreatePopupMenu();
      if (!menu) return false;
      for (std::size_t i = 0; i < choices.size(); ++i) {
#ifdef _WIN32
        const UINT flags = MF_STRING | (choices[i] == original_ ? MF_CHECKED : 0);
        AppendMenuW(menu, flags, i + 1, win32::utf8_to_wide(choices[i]).c_str());
#else
        MENUITEMINFO item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_ID | MIIM_STATE | MIIM_TYPE;
        item.fType = MFT_STRING;
        item.fState = choices[i] == original_ ? MFS_CHECKED : MFS_UNCHECKED;
        item.wID = static_cast<UINT>(i + 1);
        item.dwTypeData = const_cast<char*>(choices[i].c_str());
        InsertMenuItem(menu, static_cast<int>(i), TRUE, &item);
#endif
      }
      const auto choice = static_cast<std::size_t>(TrackPopupMenu(
        menu, TPM_RETURNCMD | TPM_NONOTIFY, origin.x, corner.y, 0, window, nullptr));
      DestroyMenu(menu);
      return choice > 0 && choice <= choices.size() && choices[choice - 1] != original_ &&
        controller.edit_cell(key_, revision_, column_, choices[choice - 1], error);
    }

    if (!edit) return false;
    // Keep an editor for a partially scrolled cell inside the table viewport.
    RECT viewport{};
    GetWindowRect(table, &viewport);
    origin.x = (std::max)(origin.x, viewport.left);
    corner.x = (std::min)(corner.x, viewport.right);
    ScreenToClient(window, &origin);
    ScreenToClient(window, &corner);
    control_ = edit;
#ifdef _WIN32
    SetWindowTextW(edit, win32::utf8_to_wide(original_).c_str());
#else
    SetWindowText(edit, original_.c_str());
#endif
    SetWindowPos(edit, HWND_TOP, origin.x, origin.y, (std::max)(32, static_cast<int>(corner.x - origin.x)),
                 (std::max)(20, static_cast<int>(corner.y - origin.y)), 0);
    ShowWindow(edit, SW_SHOW);
    SetFocus(edit);
    SendMessage(edit, EM_SETSEL, 0, -1);
    return false;
  }

private:
  HWND control_ = nullptr;
  std::string key_, revision_, column_, original_;
};

} // namespace reaadr::ui
