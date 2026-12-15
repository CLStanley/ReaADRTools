#ifndef _WIN32

#include "cue_manager_window.cpp"
#include "reaadr_ui.hpp"
#include "cue_manager_window_layout.hpp"
#include "popup_position.hpp"

#include "reaadr_reaper/window_docking.hpp"

#include <algorithm>
#include <cstring>

namespace reaadr::ui {
namespace {

constexpr int kSwellMinWidth = 760;
constexpr int kSwellMinHeight = 560;
CueManagerWindowLayout g_layout(kSwellMinWidth, kSwellMinHeight);
constexpr UINT_PTR kRevisionTimer = 1;
constexpr UINT kRevisionPollMs = 250;

CueManagerLifecycle::WindowHandle lifecycle_handle(HWND hwnd)
{
  return reinterpret_cast<CueManagerLifecycle::WindowHandle>(hwnd);
}

HWND find_label_by_vertical_order(HWND hwnd, const char* text, bool bottommost)
{
  if (!hwnd || !text) return nullptr;
  HWND best = nullptr;
  long best_top = bottommost ? -2147483647L : 2147483647L;
  for (HWND child = GetWindow(hwnd, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
    char value[128] = {};
    GetWindowText(child, value, sizeof(value));
    if (std::strcmp(value, text) != 0) continue;

    RECT rect{};
    if (!GetWindowRect(child, &rect)) continue;
    if ((bottommost && rect.top > best_top) || (!bottommost && rect.top < best_top)) {
      best = child;
      best_top = rect.top;
    }
  }
  return best;
}

void move_swell_control(HWND hwnd, int id, int x, int y, int width, int height)
{
  if (HWND control = GetDlgItem(hwnd, id))
    SetWindowPos(control, nullptr, x, y, width, height, SWP_NOZORDER);
}

void move_swell_label(HWND hwnd, const char* text, int x, int y, int width, int height, bool bottommost = true)
{
  if (HWND label = find_label_by_vertical_order(hwnd, text, bottommost))
    SetWindowPos(label, nullptr, x, y, width, height, SWP_NOZORDER);
}

void layout_swell_manager(HWND hwnd)
{
  if (!hwnd) return;
  RECT client{};
  GetClientRect(hwnd, &client);
  const int width = static_cast<int>(client.right - client.left);
  const int height = static_cast<int>(client.bottom - client.top);
  constexpr int margin = 16;
  g_columns.layout(hwnd, kColumns, 122, width);
  const int filter_top = g_columns.expanded() ? 150 : 122;
  const bool show_filter = g_controller && g_filter_panel.visible(width, g_controller->view().canonical());
  g_filter_panel.layout(hwnd, kCueCharacterFilter, filter_top, width, show_filter);
  const int list_top = filter_top + 16 + (show_filter ? CueManagerFilterPanel::kHeight : 0);
  const int content_width = std::max(1, width - margin * 2);

  move_swell_label(hwnd, "ReaADR Cue Manager", margin, 13, content_width, 18);

  // The cue filter/jump row also needs to contract with the docker rather than
  // retaining the old 1180px coordinates. At the supported minimum width the
  // fields stay usable and Go remains visible.
  const int search_width = std::max(120, std::min(220, width / 5));
  move_swell_control(hwnd, kSearchLabel, margin, 42, 48, 14);
  move_swell_control(hwnd, kSearchFilter, 66, 40, search_width, 20);
  const int character_label_x = 74 + search_width;
  move_swell_label(hwnd, "Character", character_label_x, 42, 68, 14, false);
  const int character_x = character_label_x + 70;
  const int character_width = std::max(100, std::min(170, width / 7));
  move_swell_control(hwnd, kCharacterFilter, character_x, 40, character_width, 20);
  const int status_label_x = character_x + character_width + 8;
  move_swell_label(hwnd, "Status", status_label_x, 42, 48, 14, false);
  const int status_x = status_label_x + 50;
  const int status_width = std::max(95, std::min(145, width / 8));
  move_swell_control(hwnd, kStatusFilter, status_x, 40, status_width, 20);
  const int apply_x = status_x + status_width + 8;
  move_swell_control(hwnd, kApplyFilter, apply_x, 40, 58, 20);
  move_swell_control(hwnd, kResetFilter, apply_x + 62, 40, 58, 20);
  const int jump_label_x = apply_x + 128;
  move_swell_label(hwnd, "Jump", jump_label_x, 42, 38, 14, false);
  const int go_width = 50;
  const int jump_x = jump_label_x + 40;
  const int jump_width = std::max(70, width - jump_x - go_width - margin - 6);
  move_swell_control(hwnd, kJumpCueId, jump_x, 40, jump_width, 20);
  move_swell_control(hwnd, kJump, jump_x + jump_width + 6, 40, go_width, 20);

  // Place the cue action row in the same pixel coordinates as the reflowed
  // filters and table. Resource positions can be scaled by the host.
  const bool compact = width < 475;
  move_swell_control(hwnd, kCueRecord, margin + (compact ? 126 : 0), compact ? 96 : 70, 140, 22);
  move_swell_control(hwnd, kAddCue, margin + 146, 70, 82, 22);
  move_swell_control(hwnd, kRemoveCue, margin + 234, 70, 96, 22);
  move_swell_control(hwnd, kCueCharacterFilter, margin + 336, 70, 118, 22);
  move_swell_control(hwnd, kCueSync, margin + 460, 70, 180, 22);

  move_swell_control(hwnd, kCueRefresh, margin, 96, 120, 24);
  const int trailing_actions = margin + (compact ? 272 : 126);
  move_swell_control(hwnd, kCueInfo, trailing_actions, 96, 90, 24);
  move_swell_control(hwnd, kColumns, trailing_actions + 96, 96, 82, 24);
  move_swell_control(hwnd, kNewCue, trailing_actions + 184, 96, 82, 24);
  move_swell_control(hwnd, kDockButton, compact ? 4 : margin + 398,
                     compact ? 70 : 96, compact ? std::clamp(width - 8, 1, 82) : 82, 24);
  const int action_y = std::max(518, height - 40);
  const int dialogue_y = action_y - 26;
  const int identity_y = dialogue_y - 26;
  const int details_y = identity_y - 32;
  const int rows_height = std::max(show_filter ? 80 : 260, details_y - 4 - list_top);

  move_swell_control(hwnd, kCueHeader, margin, list_top - 16, content_width, 14);
  move_swell_control(hwnd, kRows, margin, list_top, content_width, rows_height);
  move_swell_control(hwnd, kDetails, margin, details_y, content_width, 20);

  move_swell_label(hwnd, "Cue ID", 16, identity_y + 2, 50, 14);
  move_swell_control(hwnd, kEditCueId, 70, identity_y, 120, 20);
  move_swell_label(hwnd, "Character", 200, identity_y + 2, 68, 14);
  move_swell_control(hwnd, kEditCharacter, 270, identity_y, std::max(140, width / 4), 20);

  const int split = std::max(430, width / 2);
  move_swell_label(hwnd, "Dialogue", 16, dialogue_y + 2, 70, 14);
  move_swell_control(hwnd, kEditDialogue, 90, dialogue_y, std::max(180, split - 110), 20);
  move_swell_label(hwnd, "Notes", split + 8, dialogue_y + 2, 50, 14);
  const int type_x = std::max(split + 230, width - 180);
  const int notes_x = split + 58;
  move_swell_control(hwnd, kEditNotes, notes_x, dialogue_y,
                     type_x - 46 - notes_x, 20);
  move_swell_label(hwnd, "Type", type_x - 40, dialogue_y + 2, 40, 14);
  move_swell_control(hwnd, kEditType, type_x, dialogue_y, 100, 20);

  move_swell_label(hwnd, "Start", 16, action_y + 2, 50, 14);
  move_swell_control(hwnd, kEditStart, 70, action_y, 120, 20);
  move_swell_label(hwnd, "End", 200, action_y + 2, 40, 14);
  move_swell_control(hwnd, kEditEnd, 245, action_y, 120, 20);
  move_swell_label(hwnd, "Status", 380, action_y + 2, 50, 14);
  move_swell_control(hwnd, kEditStatus, 435, action_y, 180, 20);
  move_swell_control(hwnd, kApplyEdit, 630, action_y - 2, 100, 24);

  const int close_x = std::max(660, width - 106);
  const int next_x = std::max(564, close_x - 96);
  const int previous_x = std::max(468, next_x - 96);
  move_swell_control(hwnd, kPrevious, previous_x, action_y - 2, 90, 24);
  move_swell_control(hwnd, kNext, next_x, action_y - 2, 90, 24);
  move_swell_control(hwnd, IDCANCEL, close_x, action_y - 2, 90, 24);
  if (compact) {
    // REAPER can initially open a right docker only a few dozen pixels wide.
    // Keep the dock toggle, table scrollbar, and footer reachable at that size.
    const int footer_width = std::clamp(width - 8, 1, 90);
    const int footer_top = std::max(list_top + 50, height - 76);
    move_swell_control(hwnd, kRows, 4, list_top, std::max(1, width - 8),
                       std::max(1, footer_top - list_top - 4));
    move_swell_control(hwnd, kPrevious, 4, footer_top, footer_width, 22);
    move_swell_control(hwnd, kNext, 4, footer_top + 24, footer_width, 22);
    move_swell_control(hwnd, IDCANCEL, 4, footer_top + 48, footer_width, 22);
    // The inline editor remains available in the table. Keep the separate
    // form out of the footer until the user widens the docker.
    for (const int id : {kDetails, kEditCueId, kEditCharacter, kEditDialogue, kEditNotes,
                         kEditType, kEditStatus, kEditStart, kEditEnd, kApplyEdit})
      move_swell_control(hwnd, id, width, height, 1, 1);
    for (const char* label : {"Cue ID", "Dialogue", "Notes", "Type", "Start", "End"})
      move_swell_label(hwnd, label, width, height, 1, 1);
    move_swell_label(hwnd, "Character", width, height, 1, 1);
    move_swell_label(hwnd, "Status", width, height, 1, 1);
  }
}

void update_dock_button(HWND hwnd)
{
  SetDlgItemText(hwnd, kDockButton,
                 reaper::inspect_window_dock_state(hwnd).docked() ? "Undock" : "Dock");
}

void refresh_external_revision(HWND hwnd)
{
  if (!g_controller || !hwnd) return;
  if (g_inline_editor.active() && !g_inline_editor.focused()) finish_inline_edit(hwnd);
  if (g_inline_editor.active()) return;
  bool changed = false;
  if (!g_controller->reload_if_project_changed(changed) || !changed) return;
  refresh_rows();
  if (g_settings_window) update_tab_details(g_settings_window);
}

void close_swell_manager(HWND hwnd)
{
  if (!hwnd) return;
  KillTimer(hwnd, kRevisionTimer);
  if (g_settings_window) DestroyWindow(g_settings_window);
  if (g_controller) g_layout.save(hwnd, *g_controller);
  g_inline_editor.cancel();
  g_hover.dismiss(GetDlgItem(hwnd, kHoverPopup));
  const auto dock = reaper::inspect_window_dock_state(hwnd);
  if (dock.docked()) reaper::remove_window_from_docker(hwnd);
  DestroyWindow(hwnd);
}

bool show_settings(HWND owner)
{
  const bool opening = !g_settings_window;
  if (opening)
    CreateDialogParam(nullptr, MAKEINTRESOURCE(kSettingsDialog), owner, settings_proc, 0);
  if (!g_settings_window) return false;
  if (opening) center_popup(g_settings_window, owner, WindowCenter::Monitor);
  ShowWindow(g_settings_window, SW_SHOW);
  // SWELL may apply the window manager's initial placement during mapping.
  if (opening) center_popup(g_settings_window, owner, WindowCenter::Monitor);
  SetForegroundWindow(g_settings_window);
  return true;
}

void open_requested_settings_section(HWND owner, CueManagerController& controller)
{
  // Route legacy launch requests to Settings while the table stays visible.
  const auto& tab = controller.view().active_tab;
  int section = 0;
  if (tab == "import") section = kTabImport;
  else if (tab == "session") section = kTabSession;
  else if (tab == "reports") section = kTabReports;
  else if (tab == "overlay") section = kTabOverlay;
  else if (tab == "preferences") section = kTabPreferences;
  else if (tab == "help") section = kTabHelp;
  if (section && show_settings(owner)) {
    SendMessage(g_settings_window, WM_COMMAND, section, 0);
    controller.set_tab("cues");
  }
}

INT_PTR modeless_cue_manager_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
  if (message == WM_SIZE) {
    layout_swell_manager(hwnd);
    return 1;
  }

  if (message == WM_TIMER && static_cast<UINT_PTR>(wparam) == kRevisionTimer) {
    g_layout.capture_floating(hwnd);
    update_dock_button(hwnd);
    refresh_external_revision(hwnd);
    update_timecode_cells(hwnd);
    g_columns.update_width(hwnd, GetDlgItem(hwnd, kRows));
    if (g_controller) {
      g_hover.update(hwnd, GetDlgItem(hwnd, kRows), GetDlgItem(hwnd, kHoverPopup),
                     g_controller->view(), g_inline_editor.active(),
                     {{kJump, "jump"}, {kPrevious, "prev"}, {kNext, "next"},
                      {kCueRecord, "record"}, {kAddCue, "add"}, {kRemoveCue, "remove"},
                      {kCueCharacterFilter, "filter"}, {kCueRefresh, "sync"},
                      {kCueSync, "region_timing"}, {kCueInfo, "info"},
                      {kColumns, "columns"}, {kApplyEdit, "apply_edit"}});
    }
    return 1;
  }

  if (message == CueManagerInlineEditor::kCommitMessage) {
    finish_inline_edit(hwnd);
    if (!g_inline_editor.active()) SetFocus(GetDlgItem(hwnd, kRows));
    return 1;
  }
  if (message == CueManagerInlineEditor::kCancelMessage) {
    g_inline_editor.cancel();
    SetFocus(GetDlgItem(hwnd, kRows));
    return 1;
  }
  if (message == CueManagerInlineEditor::kNavigateMessage) {
    finish_inline_edit(hwnd);
    if (g_inline_editor.active()) return 1;
    if (g_controller && g_controller->navigate_keyboard(wparam != 0))
      refresh_rows();
    else if (g_controller && !g_controller->view().error.empty())
      show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
    return 1;
  }

  if (message == WM_COMMAND && g_controller) {
    if (LOWORD(wparam) == kCueCharacterFilter) {
      RECT rect{};
      GetClientRect(hwnd, &rect);
      if (rect.right < CueManagerFilterPanel::kMinWidth) {
        g_controller->trigger_action("character_filter");
        refresh_rows();
      } else {
        g_filter_panel.toggle();
        g_filter_panel.refresh(hwnd, *g_controller);
        layout_swell_manager(hwnd);
      }
      return 1;
    }
    std::string error;
    bool redraw = false;
    if (g_filter_panel.handle(hwnd, wparam, *g_controller, error, redraw)) {
      if (redraw) {
        if (!error.empty()) g_controller->reload();
        refresh_rows();
      }
      if (!error.empty()) show_message(hwnd, error.c_str(), "ReaADR Character Filter", 0);
      return 1;
    }
  }

  if (message == WM_COMMAND && LOWORD(wparam) == kColumns) {
    g_columns.toggle();
    layout_swell_manager(hwnd);
    g_columns.update_width(hwnd, GetDlgItem(hwnd, kRows));
    return 1;
  }
  if (message == WM_COMMAND && g_columns.command(hwnd, GetDlgItem(hwnd, kRows), LOWORD(wparam)))
    return 1;

  if (message == WM_COMMAND && LOWORD(wparam) == kDockButton) {
    if (!g_layout.toggle(hwnd))
      show_message(hwnd, "REAPER could not change the Cue Manager's dock state.", "ReaADR Cue Manager", 0);
    update_dock_button(hwnd);
    layout_swell_manager(hwnd);
    return 1;
  }

  if (message == WM_CLOSE ||
      (message == WM_COMMAND && (LOWORD(wparam) == IDOK || LOWORD(wparam) == IDCANCEL))) {
    close_swell_manager(hwnd);
    return 1;
  }

  if (message == WM_DESTROY) {
    if (g_settings_window) DestroyWindow(g_settings_window);
    KillTimer(hwnd, kRevisionTimer);
    cue_manager_lifecycle().closed(lifecycle_handle(hwnd));
    g_window = nullptr;
    g_controller = nullptr;
    return 0;
  }

  return cue_manager_proc(hwnd, message, wparam, lparam);
}

} // namespace

bool handle_cue_manager_key(const MSG& message)
{
  const auto window = reinterpret_cast<HWND>(cue_manager_lifecycle().window());
  return g_controller && window &&
    g_inline_editor.handle_key(window, GetDlgItem(window, kRows), message, *g_controller);
}

bool show_preferences(CueManagerController& controller)
{
  if (g_window) finish_inline_edit(g_window);
  if (g_inline_editor.active()) return false;
  g_controller = &controller;
  if (!show_settings(foreground_popup_owner())) {
    if (!g_window) g_controller = nullptr;
    return false;
  }
  SendMessage(g_settings_window, WM_COMMAND, kTabPreferences, 0);
  return true;
}

bool request_close_preferences()
{
  if (g_settings_window) DestroyWindow(g_settings_window);
  if (!g_window) g_controller = nullptr;
  return !g_settings_window;
}

bool show_cue_manager(CueManagerController& controller)
{
  auto& lifecycle = cue_manager_lifecycle();
  if (lifecycle.is_open()) {
    HWND existing = reinterpret_cast<HWND>(lifecycle.window());
    if (existing && IsWindow(existing)) {
      g_controller = &controller;
      g_frame_rate = controller.display_frame_rate();
      controller.reload();
      refresh_rows();
      if (g_settings_window) update_tab_details(g_settings_window);
      layout_swell_manager(existing);
      SetTimer(existing, kRevisionTimer, kRevisionPollMs, nullptr);
      ShowWindow(existing, SW_SHOW);
      reaper::activate_docked_window(existing);
      SetForegroundWindow(existing);
      open_requested_settings_section(existing, controller);
      return true;
    }
    lifecycle.closed(lifecycle.window());
  }

  g_controller = &controller;
  g_frame_rate = controller.display_frame_rate();
  HWND owner = foreground_popup_owner();
  HWND window = CreateDialogParam(
    nullptr, MAKEINTRESOURCE(kDialog), nullptr, modeless_cue_manager_proc, 0);
  if (!window) {
    if (!g_settings_window) g_controller = nullptr;
    return false;
  }

  if (!lifecycle.begin_open(lifecycle_handle(window))) {
    DestroyWindow(window);
    if (!g_settings_window) g_controller = nullptr;
    return false;
  }

  g_layout.open(window, controller, owner);
  layout_swell_manager(window);
  SetTimer(window, kRevisionTimer, kRevisionPollMs, nullptr);
  ShowWindow(window, SW_SHOW);
  if (controller.view().preferences.cue_manager_auto_dock) g_layout.dock(window);
  update_dock_button(window);
  UpdateWindow(window);
  open_requested_settings_section(window, controller);
  return true;
}

} // namespace reaadr::ui

#endif
