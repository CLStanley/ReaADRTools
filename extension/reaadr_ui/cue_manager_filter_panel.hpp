#pragma once

#include "cue_manager_window.hpp"

#ifdef _WIN32
#include "win32_utf8.hpp"
#endif

#include <algorithm>

namespace reaadr::ui {

// Character groups and the current group's instances stay visible next to
// the cue table so a recording pass can be adjusted without leaving the list.
class CueManagerFilterPanel {
public:
  static constexpr int kGroups = 48410, kLanes = 48411, kHide = 48412, kLaneLabel = 48413;
  static constexpr int kHeight = 114;
  static constexpr int kMinWidth = 360;

  void initialize() { expanded_ = false; character_.clear(); }
  void toggle() { expanded_ = !expanded_; }
  bool visible(int width, bool canonical) const
  { return expanded_ && canonical && width >= kMinWidth; }

  void layout(HWND window, int toggle, int y, int width, bool show) const
  {
    const int pane_width = (std::min)(280, (width - 28) / 2);
    const int lane_x = 16 + pane_width + 8;
    place(window, kHide, 16, y, pane_width, 20, show);
    place(window, kLaneLabel, lane_x, y + 2, pane_width, 18, show);
    place(window, kGroups, 16, y + 23, pane_width, 82, show);
    place(window, kLanes, lane_x, y + 23, pane_width, 82, show);
    set_text(window, toggle, show ? "Hide Filter" : "Character Filter");
  }

  void refresh(HWND window, CueManagerController& controller)
  {
    if (!expanded_ || !controller.view().canonical()) return;
    syncing_ = true;
    catalog_ = controller.character_filter_catalog();
    const auto state = controller.character_filter_state();
    SendDlgItemMessage(window, kGroups, LB_RESETCONTENT, 0, 0);
    SendDlgItemMessage(window, kLanes, LB_RESETCONTENT, 0, 0);
    CheckDlgButton(window, kHide, state && state.state.hide_inactive_regions
      ? BST_CHECKED : BST_UNCHECKED);

    if (catalog_) {
      append(window, kGroups, std::string(catalog_.show_all ? "[x] " : "[ ] ") +
             "Show All Character Cues");
      for (const auto& group : catalog_.groups) {
        append(window, kGroups, mark(group.all_active, group.partially_active) + group.character);
      }
      if (character_.empty() || !group_for(character_)) {
        const auto group = std::find_if(catalog_.groups.begin(), catalog_.groups.end(),
          [](const auto& item) { return item.targets.size() > 1; });
        character_ = group == catalog_.groups.end() ? std::string{} : group->character;
      }
      if (const auto* group = group_for(character_)) {
        set_text(window, kLaneLabel, group->character + " lanes");
        for (const auto& target : group->targets)
          append(window, kLanes, mark(target.active) + "Lane " + std::to_string(target.lane));
      } else {
        set_text(window, kLaneLabel, "Character lanes");
      }
    } else {
      set_text(window, kLaneLabel, catalog_.error);
    }
    syncing_ = false;
  }

  bool handle(HWND window, WPARAM command, CueManagerController& controller, std::string& error, bool& redraw)
  {
    redraw = false;
    const int id = LOWORD(command);
    if (id != kGroups && id != kLanes && id != kHide) return false;
    if (syncing_ || !catalog_ || !expanded_) return true;

    const bool hide = IsDlgButtonChecked(window, kHide) == BST_CHECKED;
    if (id == kHide && HIWORD(command) == BN_CLICKED) {
      redraw = true;
      controller.apply_character_filter(core::active_character_filter_tokens(catalog_), hide, error);
    } else if ((id == kGroups || id == kLanes) && HIWORD(command) == LBN_SELCHANGE) {
      const auto selected = SendDlgItemMessage(window, id, LB_GETCURSEL, 0, 0);
      if (selected < 0) return true;
      const auto index = static_cast<std::size_t>(selected);
      redraw = true;
      if (id == kGroups) {
        if (index == 0) controller.show_all_character_filter(hide, error);
        else if (index <= catalog_.groups.size()) {
          character_ = catalog_.groups[index - 1].character;
          controller.toggle_character_filter_group(character_, hide, error);
        }
      } else if (const auto* group = group_for(character_)) {
        if (index < group->targets.size())
          controller.toggle_character_filter_target(group->targets[index].key, hide, error);
      }
    }
    return true;
  }

private:
  const core::CharacterFilterGroup* group_for(const std::string& character) const
  {
    const auto it = std::find_if(catalog_.groups.begin(), catalog_.groups.end(),
      [&](const auto& group) { return group.character == character; });
    return it == catalog_.groups.end() ? nullptr : &*it;
  }

  static std::string mark(bool checked, bool partial = false)
  { return partial ? "[-] " : checked ? "[x] " : "[ ] "; }

  static void place(HWND window, int id, int x, int y, int w, int h, bool show)
  {
    const HWND control = GetDlgItem(window, id);
    if (show) SetWindowPos(control, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
    ShowWindow(control, show ? SW_SHOW : SW_HIDE);
  }

  static void set_text(HWND window, int id, const std::string& text)
  {
#ifdef _WIN32
    win32::set_control_text_utf8(window, id, text);
#else
    SetDlgItemText(window, id, text.c_str());
#endif
  }

  static void append(HWND window, int id, const std::string& text)
  {
#ifdef _WIN32
    win32::listbox_add_utf8(GetDlgItem(window, id), text);
#else
    SendDlgItemMessage(window, id, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text.c_str()));
#endif
  }

  core::CharacterFilterCatalogResult catalog_;
  std::string character_;
  bool expanded_ = false;
  bool syncing_ = false;
};

} // namespace reaadr::ui
