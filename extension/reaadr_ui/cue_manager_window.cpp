#include "cue_manager_window.hpp"
#include "reaadr_ui.hpp"
#include "cue_manager_ui_contract.hpp"
#include "reaadr_core/domain_utils.hpp"
#include "reaadr_reaper/window_docking.hpp"
#ifdef _WIN32
// Common Controls depends on the core Win32 declarations. Keep both includes
// local to the only translation unit that uses the native list-view API.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#endif
#include <reaper_plugin.h>
#ifndef _WIN32
#include <swell/swell-dlggen.h>
#endif
#include "cue_manager_inline_editor.hpp"
#include "cue_manager_hover.hpp"
#include "cue_manager_columns.hpp"
#include "cue_manager_filter_panel.hpp"

#include <algorithm>
#include <string>
#include <cstring>
#include <cctype>
#include <map>

namespace reaadr::ui {
namespace {
constexpr int kDialog = 48001, kSettingsDialog = 48151;
constexpr int kOverlayBackgroundLabel = 48153;
constexpr int kOverlayColorLabel = 48154;
constexpr int kOverlayMetadataLabel = 48155;
constexpr int kOverlayPrerollLabel = 48156;
constexpr int kQuickActionLabel1 = 48157;
constexpr int kQuickActionLabel2 = 48158;
constexpr int kQuickActionLabel3 = 48159;
constexpr int kQuickActionLabel4 = 48160;
constexpr int kHelpSearchLabel = 48161;
constexpr int kColumns = 48108;
constexpr int kRows = 48002;
constexpr int kCueHeader = 48058;
constexpr int kDetails = 48003;
constexpr int kPrevious = 48004;
constexpr int kNext = 48005;
constexpr int kCharacterFilter = 48006;
constexpr int kApplyFilter = 48007;
constexpr int kEditDialogue = 48008, kEditNotes = 48009, kEditType = 48010;
constexpr int kEditStart = 48011, kEditEnd = 48012, kEditStatus = 48013, kApplyEdit = 48014;
constexpr int kEditCueId = 48015, kEditCharacter = 48016;
constexpr int kSearchFilter = 48017, kStatusFilter = 48018, kResetFilter = 48019;
constexpr int kJumpCueId = 48020, kJump = 48021;
constexpr int kNewCue = 48022, kAddCue = 48023, kRemoveCue = 48024;
constexpr int kTabImport = 48025, kTabCues = 48026, kTabSession = 48027;
constexpr int kTabReports = 48028, kTabOverlay = 48029, kTabPreferences = 48030, kTabHelp = 48031;
constexpr int kImportRun = 48033, kImportPreview = 48035;
constexpr int kImportSelected = 48036, kImportUpdate = 48037;
constexpr int kImportFormats = 48032;
constexpr int kSearchLabel = 48150;
constexpr int kSessionValidate = 48039, kSessionRefresh = 48040, kSessionSync = 48041;
constexpr int kSessionClear = 48051, kSessionFilter = 48052, kSessionGenerate = 48140,
              kSessionDetectDialogue = 48141, kSessionAdoptLegacy = 48145;
constexpr int kOverlayRefresh = 48042;
constexpr int kOverlayActor = 48059, kOverlayEngineer = 48060,
              kOverlayStudio = 48061, kOverlayMinimal = 48062;
constexpr int kOverlayEnabled = 48063, kOverlayCueId = 48064, kOverlayCharacter = 48065,
              kOverlayDialogue = 48066, kOverlayStatus = 48067;
constexpr int kOverlayCueTimecode = 48068, kOverlayProjectTimer = 48069,
              kOverlayVisualCue = 48070, kOverlayDirection = 48071,
              kOverlayCueType = 48072, kOverlayStreamer = 48073,
              kOverlayFlash = 48074, kOverlayMetadata = 48075;
constexpr int kOverlayBgCueId = 48076, kOverlayBgCharacter = 48077,
              kOverlayBgCueTimecode = 48078, kOverlayBgProjectTimer = 48079,
              kOverlayBgDialogue = 48080, kOverlayBgDirection = 48081,
              kOverlayBgCueType = 48082, kOverlayBgStatus = 48083,
              kOverlayBgMetadata = 48084;
constexpr int kOverlayTextWhite = 48085, kOverlayTextYellow = 48086;
constexpr int kOverlayMetadataFields = 48087, kOverlayPreroll = 48088, kOverlaySaveSettings = 48089,
              kOverlayPrerollEachLoop = 48142;
constexpr int kPreferencesReload = 48054;
constexpr int kQuickAction1 = 48090, kQuickAction2 = 48091,
              kQuickAction3 = 48092, kQuickAction4 = 48093,
              kQuickActionSave = 48094;
constexpr int kPrefRememberLayout = 48095, kPrefHoverPreview = 48096,
              kPrefTooltips = 48097, kPrefNavigationWrap = 48098,
              kPrefAutoDock = 48099, kPrefSave = 48100;
constexpr int kHelpImport = 48044, kHelpCues = 48045, kHelpOverlay = 48046,
              kHelpReports = 48047, kHelpQuickActions = 48048;
constexpr int kHelpSearch = 48101, kHelpSearchRun = 48102;
constexpr int kReportsSummary = 48049, kReportsExport = 48050;
constexpr int kReportsTiming = 48103;
constexpr int kReportsMetadata = 48104;
constexpr int kCueRefresh = 48105, kCueSync = 48106, kCueRecord = 48143, kCueInfo = 48144;
constexpr int kInlineEdit = 48147, kCueCharacterFilter = 48146, kHoverPopup = 48148, kDockButton = 48149;
CueManagerHover g_hover;
CueManagerColumns g_columns;
CueManagerFilterPanel g_filter_panel;
CueManagerInlineEditor g_inline_editor;
bool g_inline_error_open = false;
CueManagerController* g_controller = nullptr;
// List notifications during rebuilding must not overwrite the canonical selection.
bool g_refreshing_rows = false;
double g_frame_rate = 24.0;
HWND g_window = nullptr;
HWND g_settings_window = nullptr;
std::string g_settings_tab = "import";

std::string display_timecode(const std::string& value)
{
  const auto parsed = core::parse_timecode(value, g_frame_rate);
  return parsed ? core::format_timecode(*parsed.seconds, g_frame_rate) : value;
}

std::string cue_editor_text(HWND hwnd, int id)
{
  const HWND control = GetDlgItem(hwnd, id);
  return read_control_text(GetWindowTextLength(control), [control](char* text, int capacity) {
    GetWindowText(control, text, capacity);
  });
}

void populate_add_editor(HWND hwnd)
{
  if (!g_controller) return;
  const core::CueManagerAddOptions cue = g_controller->default_add_options();
  SetDlgItemText(hwnd, kEditCueId, cue.cue_key.c_str());
  SetDlgItemText(hwnd, kEditCharacter, cue.character.c_str());
  SetDlgItemText(hwnd, kEditDialogue, cue.dialogue.c_str());
  SetDlgItemText(hwnd, kEditNotes, cue.notes.c_str());
  SetDlgItemText(hwnd, kEditType, cue.cue_type.c_str());
  SetDlgItemText(hwnd, kEditStart, cue.start_time.c_str());
  SetDlgItemText(hwnd, kEditEnd, cue.end_time.c_str());
  SetDlgItemText(hwnd, kEditStatus, cue.status.c_str());
  SetDlgItemText(hwnd, kDetails, "New cue: edit the fields below, then choose Add Cue");
}

void update_editor(HWND hwnd)
{
  const core::CueManagerRow* row = g_controller ? g_controller->selected_row() : nullptr;
  SetDlgItemText(hwnd, kEditCueId, row ? row->cue_key.c_str() : "");
  SetDlgItemText(hwnd, kEditCharacter, row ? row->character.c_str() : "");
  SetDlgItemText(hwnd, kEditDialogue, row ? row->dialogue.c_str() : "");
  SetDlgItemText(hwnd, kEditNotes, row ? row->notes.c_str() : "");
  SetDlgItemText(hwnd, kEditType, row ? row->cue_type.c_str() : "");
  SetDlgItemText(hwnd, kEditStart, row ? row->start_time.c_str() : "");
  SetDlgItemText(hwnd, kEditEnd, row ? row->end_time.c_str() : "");
  SetDlgItemText(hwnd, kEditStatus, row ? row->status.c_str() : "");
}

void update_details(HWND hwnd)
{
  if (!g_controller) return;
  SetDlgItemText(hwnd, kDetails, g_controller->selected_cue_summary().c_str());
  update_editor(hwnd);
}

void update_timecode_cells(HWND hwnd)
{
  if (!g_controller) return;
  const double rate = g_controller->display_frame_rate();
  if (rate == g_frame_rate) return;
  g_frame_rate = rate;
  const auto& rows = g_controller->view().cues.rows;
  HWND table = GetDlgItem(hwnd, kRows);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    const std::string times[] = {display_timecode(rows[i].start_time), display_timecode(rows[i].end_time)};
    for (int column = 0; column < 2; ++column) {
      ListView_SetItemText(table, static_cast<int>(i), column + 2, const_cast<char*>(times[column].c_str()));
    }
  }
}

void update_settings_availability()
{
  if (!g_controller || !g_settings_window) return;
  const bool editable = g_controller->view().canonical();
  for (const int id : {kCueSync, kCueRefresh, kSessionRefresh, kSessionSync, kSessionClear,
                       kSessionFilter})
    EnableWindow(GetDlgItem(g_settings_window, id), editable);
}

void refresh_rows()
{
  const HWND hwnd = g_window;
  if (!g_controller || !hwnd) return;
  update_settings_availability();
  const bool editable = g_controller->view().canonical();
  for (const int id : {kNewCue, kAddCue, kRemoveCue, kCueSync, kCueRefresh, kCueRecord,
                       kCueInfo, kCueCharacterFilter, kApplyEdit, kEditCueId, kEditCharacter,
                       kEditStart, kEditEnd, kEditStatus, kEditType, kEditDialogue, kEditNotes})
    EnableWindow(GetDlgItem(hwnd, id), editable);
  SetDlgItemText(hwnd, kCueHeader, g_controller->cue_list_summary().c_str());
  g_filter_panel.refresh(hwnd, *g_controller);
  g_hover.dismiss(GetDlgItem(hwnd, kHoverPopup));
  g_refreshing_rows = true;
  const HWND table = GetDlgItem(hwnd, kRows);
  ListView_DeleteAllItems(table);
  g_frame_rate = g_controller->display_frame_rate();
  const auto& headings = core::cue_manager_columns();
  for (std::size_t i = 0; i < headings.size(); ++i) {
    auto title = g_controller->column_heading(headings[i]);
    LVCOLUMN heading{};
    heading.mask = LVCF_TEXT;
    heading.pszText = title.data();
    ListView_SetColumn(table, static_cast<int>(i), &heading);
  }

  const auto& view = g_controller->view();
  int selected = -1;
  for (std::size_t i = 0; i < view.cues.rows.size(); ++i) {
    const auto& row = view.cues.rows[i];
    const std::string cells[] = {row.cue_key, row.character, display_timecode(row.start_time),
      display_timecode(row.end_time), row.status, row.cue_type, row.dialogue, row.notes};
    LVITEM item{};
    item.mask = LVIF_TEXT;
    item.iItem = static_cast<int>(i);
    item.pszText = const_cast<char*>(cells[0].c_str());
    ListView_InsertItem(table, &item);
    for (int column = 1; column < 8; ++column)
      ListView_SetItemText(table, item.iItem, column, const_cast<char*>(cells[column].c_str()));
    if (row.selected) selected = static_cast<int>(i);
  }
  if (selected >= 0) {
    ListView_SetItemState(table, selected, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    ListView_EnsureVisible(table, selected, FALSE);
  }
  update_details(hwnd);
  g_refreshing_rows = false;
}

void finish_inline_edit(HWND hwnd)
{
  if (!g_controller || g_inline_error_open) return;
  std::string error;
  if (g_inline_editor.finish(*g_controller, error)) refresh_rows();
  if (!error.empty()) {
    g_inline_error_open = true;
    show_message(hwnd, error.c_str(), "ReaADR Cue Manager", 0);
    g_inline_editor.refocus();
    g_inline_error_open = false;
  }
}


void apply_tab_visibility(HWND hwnd, const std::string& tab)
{
  const bool import = tab == "import";
  const bool cues = tab == "cues";
  const int import_controls[] = {
    kImportFormats, kImportRun, kImportPreview, kImportSelected, kImportUpdate,
  };
  for (const int id : import_controls)
    ShowWindow(GetDlgItem(hwnd, id), import ? SW_SHOW : SW_HIDE);

  for (const int id : {kCueRefresh, kCueSync})
    ShowWindow(GetDlgItem(hwnd, id), cues ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kDetails), import || tab == "help" ? SW_HIDE : SW_SHOW);

  const int session_controls[] = {
    kSessionValidate, kSessionRefresh, kSessionSync, kSessionGenerate, kSessionDetectDialogue,
    kSessionClear, kSessionFilter, kSessionAdoptLegacy,
  };
  for (const int id : session_controls)
    ShowWindow(GetDlgItem(hwnd, id), tab == "session" ? SW_SHOW : SW_HIDE);

  ShowWindow(GetDlgItem(hwnd, kOverlayRefresh), tab == "overlay" ? SW_SHOW : SW_HIDE);
  const int overlay_profiles[] = {kOverlayActor, kOverlayEngineer, kOverlayStudio, kOverlayMinimal,
    kOverlayBackgroundLabel, kOverlayColorLabel, kOverlayMetadataLabel, kOverlayPrerollLabel};
  for (const int id : overlay_profiles)
    ShowWindow(GetDlgItem(hwnd, id), tab == "overlay" ? SW_SHOW : SW_HIDE);
  const int overlay_toggles[] = {kOverlayEnabled, kOverlayCueId, kOverlayCharacter,
    kOverlayDialogue, kOverlayStatus, kOverlayCueTimecode, kOverlayProjectTimer,
    kOverlayVisualCue, kOverlayDirection, kOverlayCueType, kOverlayStreamer,
    kOverlayFlash, kOverlayMetadata, kOverlayBgCueId, kOverlayBgCharacter,
    kOverlayBgCueTimecode, kOverlayBgProjectTimer, kOverlayBgDialogue,
    kOverlayBgDirection, kOverlayBgCueType, kOverlayBgStatus, kOverlayBgMetadata};
  for (const int id : overlay_toggles)
    ShowWindow(GetDlgItem(hwnd, id), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlayTextWhite), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlayTextYellow), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlayMetadataFields), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlayPreroll), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlaySaveSettings), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kOverlayPrerollEachLoop), tab == "overlay" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kPreferencesReload), tab == "preferences" ? SW_SHOW : SW_HIDE);
  const int quick_controls[] = {kQuickAction1, kQuickAction2, kQuickAction3, kQuickAction4, kQuickActionSave,
    kQuickActionLabel1, kQuickActionLabel2, kQuickActionLabel3, kQuickActionLabel4};
  for (const int id : quick_controls)
    ShowWindow(GetDlgItem(hwnd, id), tab == "preferences" ? SW_SHOW : SW_HIDE);
  const int pref_controls[] = {kPrefRememberLayout, kPrefHoverPreview, kPrefTooltips,
                               kPrefNavigationWrap, kPrefAutoDock, kPrefSave};
  for (const int id : pref_controls)
    ShowWindow(GetDlgItem(hwnd, id), tab == "preferences" ? SW_SHOW : SW_HIDE);
  const int help_controls[] = {kHelpImport, kHelpCues, kHelpOverlay, kHelpReports, kHelpQuickActions, kHelpSearchLabel};
  for (const int id : help_controls)
    ShowWindow(GetDlgItem(hwnd, id), tab == "help" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kHelpSearch), tab == "help" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kHelpSearchRun), tab == "help" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kReportsSummary), tab == "reports" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kReportsExport), tab == "reports" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kReportsTiming), tab == "reports" ? SW_SHOW : SW_HIDE);
  ShowWindow(GetDlgItem(hwnd, kReportsMetadata), tab == "reports" ? SW_SHOW : SW_HIDE);
}

void update_tab_details(HWND hwnd)
{
  if (!g_controller) return;
  const auto& view = g_controller->view();
  if (hwnd != g_settings_window) return;
  const auto& tab = g_settings_tab;
  std::string details;
  if (tab == "session" || tab == "reports") {
    details = "Session: " + view.session_name + " | Cues: " +
      std::to_string(view.total_cues) + " | Revision: " + view.revision;
  } else if (tab == "overlay") {
    details = "Overlay profile: " + core::detect_overlay_profile(view.preferences.overlay);
  } else if (tab == "preferences") {
    details = "Hover preview: " + std::string(view.preferences.hover_preview ? "on" : "off") +
      " | Tooltips: " + (view.preferences.tooltips ? "on" : "off") +
      " | Navigation wrap: " + (view.preferences.navigation_wrap ? "on" : "off") +
      " | Quick actions: ";
    for (std::size_t index = 0; index < view.preferences.quick_actions.size(); ++index) {
      if (index) details += ", ";
      details += std::to_string(index + 1) + "=" + view.preferences.quick_actions[index];
    }
  } else if (tab == "cues") {
    details = g_controller->cue_list_summary();
  }
  SetDlgItemText(hwnd, kDetails, details.c_str());
}

void update_overlay_controls(HWND hwnd)
{
  if (!g_controller) return;
  const auto& overlay = g_controller->view().preferences.overlay;
  const std::pair<int, bool> values[] = {
    {kOverlayEnabled, overlay.enabled}, {kOverlayCueId, overlay.show_cue_id},
    {kOverlayCharacter, overlay.show_character}, {kOverlayDialogue, overlay.show_dialogue},
    {kOverlayStatus, overlay.show_status}, {kOverlayCueTimecode, overlay.show_cue_timecode},
    {kOverlayProjectTimer, overlay.show_project_timer}, {kOverlayVisualCue, overlay.show_visual_cue},
    {kOverlayDirection, overlay.show_direction}, {kOverlayCueType, overlay.show_cue_type},
    {kOverlayStreamer, overlay.show_streamer}, {kOverlayFlash, overlay.show_flash},
    {kOverlayMetadata, overlay.show_metadata}, {kOverlayBgCueId, overlay.bg_cue_id},
    {kOverlayBgCharacter, overlay.bg_character}, {kOverlayBgCueTimecode, overlay.bg_cue_timecode},
    {kOverlayBgProjectTimer, overlay.bg_project_timer}, {kOverlayBgDialogue, overlay.bg_dialogue},
    {kOverlayBgDirection, overlay.bg_direction}, {kOverlayBgCueType, overlay.bg_cue_type},
    {kOverlayBgStatus, overlay.bg_status}, {kOverlayBgMetadata, overlay.bg_metadata},
    {kOverlayPrerollEachLoop, overlay.include_preroll_each_loop},
  };
  for (const auto& value : values) CheckDlgButton(hwnd, value.first, value.second ? BST_CHECKED : BST_UNCHECKED);
  SetDlgItemText(hwnd, kOverlayMetadataFields, overlay.metadata_fields.c_str());
  SetDlgItemText(hwnd, kOverlayPreroll, std::to_string(overlay.preroll_seconds).c_str());
}

void update_quick_action_controls(HWND hwnd)
{
  if (!g_controller) return;
  const auto& actions = g_controller->view().preferences.quick_actions;
  const int ids[] = {kQuickAction1, kQuickAction2, kQuickAction3, kQuickAction4};
  for (std::size_t index = 0; index < actions.size(); ++index)
    SetDlgItemText(hwnd, ids[index], actions[index].c_str());
}

void update_preference_controls(HWND hwnd)
{
  if (!g_controller) return;
  const auto& preferences = g_controller->view().preferences;
  CheckDlgButton(hwnd, kPrefRememberLayout, preferences.remember_layout ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(hwnd, kPrefHoverPreview, preferences.hover_preview ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(hwnd, kPrefTooltips, preferences.tooltips ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(hwnd, kPrefNavigationWrap, preferences.navigation_wrap ? BST_CHECKED : BST_UNCHECKED);
  CheckDlgButton(hwnd, kPrefAutoDock, preferences.cue_manager_auto_dock ? BST_CHECKED : BST_UNCHECKED);
}

const char* overlay_key_for_control(int id)
{
  switch (id) {
    case kOverlayEnabled: return "enabled"; case kOverlayCueId: return "show_cue_id";
    case kOverlayCharacter: return "show_character"; case kOverlayDialogue: return "show_dialogue";
    case kOverlayStatus: return "show_status"; case kOverlayCueTimecode: return "show_cue_timecode";
    case kOverlayProjectTimer: return "show_project_timer"; case kOverlayVisualCue: return "show_visual_cue";
    case kOverlayDirection: return "show_direction"; case kOverlayCueType: return "show_cue_type";
    case kOverlayStreamer: return "show_streamer"; case kOverlayFlash: return "show_flash";
    case kOverlayMetadata: return "show_metadata"; case kOverlayBgCueId: return "bg_cue_id";
    case kOverlayBgCharacter: return "bg_character"; case kOverlayBgCueTimecode: return "bg_cue_timecode";
    case kOverlayBgProjectTimer: return "bg_project_timer"; case kOverlayBgDialogue: return "bg_dialogue";
    case kOverlayBgDirection: return "bg_direction"; case kOverlayBgCueType: return "bg_cue_type";
    case kOverlayBgStatus: return "bg_status"; case kOverlayBgMetadata: return "bg_metadata";
    default: return nullptr;
  }
}

#ifndef _WIN32
INT_PTR cue_manager_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
  if (message == WM_INITDIALOG) {
    g_window = hwnd;
    g_columns.initialize(hwnd);
    g_filter_panel.initialize();
    g_columns.layout(hwnd, kColumns, 122, 1180);
    const HWND table = GetDlgItem(hwnd, kRows);
    ShowWindow(GetDlgItem(hwnd, kInlineEdit), SW_HIDE);
    ShowWindow(GetDlgItem(hwnd, kHoverPopup), SW_HIDE);
    // SWELL fast-click columns report the exact cell even on an already selected row.
    SWELL_SetListViewFastClickMask(table, 0xff);
    ListView_SetExtendedListViewStyleEx(table, 0, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES);
    const auto& columns = core::cue_manager_columns();
    for (std::size_t i = 0; i < columns.size(); ++i) {
      LVCOLUMN column{};
      column.mask = LVCF_TEXT | LVCF_WIDTH;
      column.pszText = const_cast<char*>(columns[i].label.c_str());
      column.cx = columns[i].width;
      ListView_InsertColumn(table, static_cast<int>(i), &column);
    }
    for (const auto& choice : core::cue_manager_type_choices())
      SendDlgItemMessage(hwnd, kEditType, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
    for (const auto& choice : core::cue_manager_status_choices())
      SendDlgItemMessage(hwnd, kEditStatus, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
    SendDlgItemMessage(hwnd, kStatusFilter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>("Any"));
    for (const auto& choice : core::cue_manager_status_choices())
      SendDlgItemMessage(hwnd, kStatusFilter, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
    SetDlgItemText(hwnd, kStatusFilter, "Any");
    refresh_rows();
    return 1;
  }
  if (message == WM_NOTIFY && hwnd == g_window && g_controller && !g_refreshing_rows) {
    const auto* header = reinterpret_cast<const NMHDR*>(lparam);
    if (header && header->idFrom == kRows) {
      const auto* change = reinterpret_cast<const NMLISTVIEW*>(lparam);
      if (header->code == LVN_COLUMNCLICK) {
        const auto& columns = core::cue_manager_columns();
        if (change->iSubItem >= 0 && static_cast<std::size_t>(change->iSubItem) < columns.size() &&
            g_controller->sort_by(columns[change->iSubItem].key)) refresh_rows();
      } else if ((header->code == LVN_ITEMCHANGED && (change->uNewState & LVIS_SELECTED))
                 || header->code == NM_CLICK
      ) {
        if (change->iItem < 0) return 0;
        // SWELL selection notifications omit uChanged; uNewState identifies selection.
        if (g_controller->select_index(change->iItem, true)) {
          if (header->code == NM_CLICK) {
            g_refreshing_rows = true;
            ListView_SetItemState(GetDlgItem(hwnd, kRows), change->iItem,
                                  LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
            g_refreshing_rows = false;
          }
          update_details(hwnd);
        } else {
          // Undo the visual highlight as well as the persisted selection; the
          // refresh guard suppresses recursive notifications while rebuilding.
          const auto error = g_controller->view().error;
          refresh_rows();
          if (!error.empty()) show_message(hwnd, error.c_str(), "ReaADR Cue Manager", 0);
        }
      } else if (header->code == NM_DBLCLK && g_controller->view().canonical()) {
        if (g_inline_editor.active()) { finish_inline_edit(hwnd); return 0; }
        std::string error;
        if (g_inline_editor.begin(hwnd, GetDlgItem(hwnd, kRows), GetDlgItem(hwnd, kInlineEdit),
                                  change->iItem, change->iSubItem, g_frame_rate, *g_controller, error))
          refresh_rows();
        if (!error.empty()) show_message(hwnd, error.c_str(), "ReaADR Cue Manager", 0);
      }
    }
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kApplyFilter) {
    char query[256] = {}, character[256] = {}, status[128] = {};
    GetDlgItemText(hwnd, kSearchFilter, query, sizeof(query));
    GetDlgItemText(hwnd, kCharacterFilter, character, sizeof(character));
    GetDlgItemText(hwnd, kStatusFilter, status, sizeof(status));
    if (std::strcmp(status, "Any") == 0) status[0] = '\0';
    if (g_controller && g_controller->set_filters(query, character, status)) refresh_rows();
    return 1;
  }
  if (message == WM_COMMAND && g_controller) {
    const int command = LOWORD(wparam);
    if (command == kImportRun || command == kImportPreview ||
        command == kImportSelected || command == kImportUpdate) {
      const char* mode = command == kImportSelected ? "selected" :
                         command == kImportUpdate ? "update" : "all";
      g_controller->trigger_import({}, command == kImportPreview, mode, {});
      refresh_rows();
      update_tab_details(hwnd);
      return 1;
    }
  }
  if (message == WM_COMMAND &&
      (LOWORD(wparam) == kSessionValidate || LOWORD(wparam) == kSessionRefresh ||
       LOWORD(wparam) == kSessionSync || LOWORD(wparam) == kSessionGenerate ||
       LOWORD(wparam) == kSessionDetectDialogue || LOWORD(wparam) == kSessionAdoptLegacy ||
       LOWORD(wparam) == kCueRefresh ||
       LOWORD(wparam) == kCueSync)) {
    if (g_controller) {
      const char* action = LOWORD(wparam) == kSessionValidate ? "validate_session" :
        (LOWORD(wparam) == kSessionRefresh || LOWORD(wparam) == kCueRefresh) ? "refresh_session" :
        LOWORD(wparam) == kSessionGenerate ? "generate_cues" :
        LOWORD(wparam) == kSessionDetectDialogue ? "detect_dialogue" :
        LOWORD(wparam) == kSessionAdoptLegacy ? "adopt_legacy_project" : "sync_regions";
      g_controller->trigger_action(action);
      if (g_controller->reload()) {
        refresh_rows();
        update_tab_details(hwnd);
      } else {
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kSessionClear) {
    if (g_controller) {
      std::string character;
      char buffer[512] = {};
      GetDlgItemText(g_window, kCharacterFilter, buffer, sizeof(buffer));
      character = buffer;
      std::string prompt = "Clear generated cues";
      if (!character.empty()) prompt += " for " + character;
      prompt += "?\n\nThis rebuilds the native generated cue artifacts for the selected scope.";
      if (show_message(hwnd, prompt.c_str(), "ReaADR Cue Manager", MB_YESNO | MB_ICONWARNING) == IDYES) {
        g_controller->trigger_action("clear_character_cues");
        if (!g_controller->view().error.empty())
          show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
        else if (g_controller->reload()) { refresh_rows(); update_tab_details(hwnd); }
      }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kSessionFilter) {
    if (g_controller) {
      g_controller->trigger_action("character_filter");
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { refresh_rows(); update_tab_details(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kOverlayRefresh) {
    if (g_controller) {
      g_controller->trigger_action("refresh_overlay");
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) {
        update_tab_details(hwnd);
        update_overlay_controls(hwnd);
        update_quick_action_controls(hwnd);
        update_preference_controls(hwnd);
      }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) >= kOverlayActor && LOWORD(wparam) <= kOverlayMinimal) {
    if (g_controller) {
      const char* profile = LOWORD(wparam) == kOverlayActor ? "actor" :
        LOWORD(wparam) == kOverlayEngineer ? "engineer" :
        LOWORD(wparam) == kOverlayStudio ? "studio" : "minimal";
      g_controller->trigger_action(std::string("overlay_profile:") + profile);
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { update_tab_details(hwnd); update_overlay_controls(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) >= kOverlayEnabled && LOWORD(wparam) <= kOverlayBgMetadata) {
    if (g_controller) {
      if (const char* key = overlay_key_for_control(LOWORD(wparam))) {
        g_controller->trigger_action(std::string("overlay_toggle:") + key);
        if (!g_controller->view().error.empty())
          show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
        else if (g_controller->reload()) { update_tab_details(hwnd); update_overlay_controls(hwnd); }
      }
    }
    return 1;
  }
  if (message == WM_COMMAND &&
      (LOWORD(wparam) == kOverlayTextWhite || LOWORD(wparam) == kOverlayTextYellow)) {
    if (g_controller) {
      g_controller->trigger_action(std::string("overlay_text_color:") +
        (LOWORD(wparam) == kOverlayTextYellow ? "yellow" : "white"));
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { update_tab_details(hwnd); update_overlay_controls(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kOverlayPrerollEachLoop) {
    if (g_controller) {
      g_controller->trigger_action("overlay_toggle:include_preroll_each_loop");
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { update_tab_details(hwnd); update_overlay_controls(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kOverlaySaveSettings) {
    if (g_controller) {
      char metadata[512] = {}, preroll[64] = {};
      GetDlgItemText(hwnd, kOverlayMetadataFields, metadata, sizeof(metadata));
      GetDlgItemText(hwnd, kOverlayPreroll, preroll, sizeof(preroll));
      g_controller->trigger_action(std::string("overlay_settings:") + metadata + "|" + preroll);
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else {
        refresh_rows();
        update_tab_details(hwnd);
        update_overlay_controls(hwnd);
      }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kPreferencesReload) {
    if (g_controller && g_controller->reload()) update_tab_details(hwnd);
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kQuickActionSave) {
    if (g_controller) {
      char values[4][64] = {};
      const int ids[] = {kQuickAction1, kQuickAction2, kQuickAction3, kQuickAction4};
      std::string action = "quick_actions:";
      for (int index = 0; index < 4; ++index) {
        GetDlgItemText(hwnd, ids[index], values[index], sizeof(values[index]));
        if (index) action += ',';
        action += values[index];
      }
      g_controller->trigger_action(action);
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { update_tab_details(hwnd); update_quick_action_controls(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kPrefSave) {
    if (g_controller) {
      const int ids[] = {kPrefRememberLayout, kPrefHoverPreview, kPrefTooltips,
                         kPrefNavigationWrap, kPrefAutoDock};
      const char* keys[] = {"remember_layout", "hover_preview", "tooltips",
                            "navigation_wrap", "cue_manager_auto_dock"};
      std::string action = "preference_toggles:";
      for (int index = 0; index < 5; ++index) {
        if (index) action += ',';
        action += keys[index];
        action += '=';
        action += IsDlgButtonChecked(hwnd, ids[index]) == BST_CHECKED ? "1" : "0";
      }
      g_controller->trigger_action(action);
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) { update_tab_details(hwnd); update_preference_controls(hwnd); }
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) >= kHelpImport && LOWORD(wparam) <= kHelpQuickActions) {
    const char* title = "ReaADR Manager Help";
    const char* text = LOWORD(wparam) == kHelpImport ?
      "Import loads CSV, TSV, TAB, TXT, or XLSX cue sheets. Preview headers first, then use optional key=column mappings. Modes are all, selected, or update." :
      LOWORD(wparam) == kHelpCues ?
      "Cue Management filters and edits the canonical ADR session. Select a row to edit dialogue, timing, status, or type; changes rebuild generated artifacts transactionally." :
      LOWORD(wparam) == kHelpOverlay ?
      "Video Overlay rebuilds overlay effects from the canonical session model. Refresh after changing cues or overlay preferences." :
      LOWORD(wparam) == kHelpReports ?
      "Reports can export cue and recording information for review or spreadsheet workflows. Export remains available from the established ReaADR action surface." :
      "Quick Actions are exposed through the ReaADR action and menu surface. Use Session Tools for validation, refresh, and region synchronization.";
    show_message(hwnd, text, title, 0);
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kHelpSearchRun) {
    char query[256] = {};
    GetDlgItemText(hwnd, kHelpSearch, query, sizeof(query));
    std::string value(query);
    for (char& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    const char* result = value.find("import") != std::string::npos ?
      "Import Help: use CSV, TSV, TAB, TXT, or XLSX files; preview headers and configure mappings." :
      value.find("cue") != std::string::npos ?
      "Cue Help: browse, filter, edit, navigate, and refresh canonical session cues." :
      value.find("overlay") != std::string::npos ?
      "Overlay Help: choose a profile, toggle elements, edit metadata/preroll, and refresh." :
      value.find("report") != std::string::npos || value.find("export") != std::string::npos ?
      "Reports Help: review the session summary or export the canonical cue model to CSV." :
      value.find("quick") != std::string::npos || value.find("preference") != std::string::npos ?
      "Preferences Help: configure quick actions and persisted Manager UI toggles." :
      "Search topics: import, cues, overlay, reports, quick actions, preferences.";
    show_message(hwnd, result, "ReaADR Manager Help", 0);
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kReportsSummary) {
    if (g_controller) {
      const auto& view = g_controller->view();
      std::string summary = "Session: " + view.session_name +
        "\nRevision: " + view.revision +
        "\nTotal cues: " + std::to_string(view.total_cues) +
        "\nVisible cues: " + std::to_string(view.cues.rows.size());
      std::map<std::string, int> characters, statuses;
      for (const auto& row : view.cues.rows) {
        ++characters[row.character];
        ++statuses[row.status];
      }
      summary += "\n\nCharacters:";
      for (const auto& entry : characters)
        summary += "\n  " + entry.first + ": " + std::to_string(entry.second);
      summary += "\n\nStatuses:";
      for (const auto& entry : statuses)
        summary += "\n  " + entry.first + ": " + std::to_string(entry.second);
      show_message(hwnd, summary.c_str(), "ReaADR Session Summary", 0);
    }
    return 1;
  }
  if (message == WM_COMMAND &&
      (LOWORD(wparam) == kReportsExport || LOWORD(wparam) == kReportsTiming ||
       LOWORD(wparam) == kReportsMetadata)) {
    if (g_controller) {
      const char* action = LOWORD(wparam) == kReportsExport ? "export_cue_sheet" :
        LOWORD(wparam) == kReportsTiming ? "export_timing_report" : "export_session_metadata";
      g_controller->trigger_action(action);
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
    }
    return 1;
  }
  if (message == WM_COMMAND && (LOWORD(wparam) == kCueRecord || LOWORD(wparam) == kCueInfo)) {
    if (g_controller) {
      g_controller->trigger_action(LOWORD(wparam) == kCueRecord ? "record_cue" : "cue_info");
      if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
      else if (g_controller->reload()) refresh_rows();
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kResetFilter) {
    SetDlgItemText(hwnd, kSearchFilter, "");
    SetDlgItemText(hwnd, kCharacterFilter, "");
    SetDlgItemText(hwnd, kStatusFilter, "Any");
    if (g_controller && g_controller->set_filters({}, {}, {})) refresh_rows();
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kJump) {
    char cue_id[128] = {};
    GetDlgItemText(hwnd, kJumpCueId, cue_id, sizeof(cue_id));
    std::string error;
    if (g_controller && g_controller->navigate_to_id(cue_id, error)) {
      refresh_rows();
    }
    else if (!error.empty()) show_message(nullptr, error.c_str(), "ReaADR Cue Manager", 0);
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kNewCue) {
    populate_add_editor(hwnd);
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kAddCue) {
    if (g_controller) {
      const auto cue_id = cue_editor_text(hwnd, kEditCueId);
      const auto character = cue_editor_text(hwnd, kEditCharacter);
      const auto dialogue = cue_editor_text(hwnd, kEditDialogue);
      const auto notes = cue_editor_text(hwnd, kEditNotes);
      const auto type = cue_editor_text(hwnd, kEditType);
      const auto start = cue_editor_text(hwnd, kEditStart);
      const auto end = cue_editor_text(hwnd, kEditEnd);
      const auto status = cue_editor_text(hwnd, kEditStatus);
      core::CueManagerAddOptions cue;
      cue.cue_key = cue_id; cue.character = character; cue.dialogue = dialogue;
      cue.notes = notes; cue.cue_type = type; cue.status = status;
      cue.start_time = start; cue.end_time = end;
      std::string error;
      if (g_controller->add_cue(cue, error)) refresh_rows();
      else if (!error.empty()) show_message(nullptr, error.c_str(), "ReaADR Cue Manager", 0);
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kRemoveCue) {
    const core::CueManagerRow* row = g_controller ? g_controller->selected_row() : nullptr;
    if (!row) {
      show_message(nullptr, "Select a cue before removing it.", "ReaADR Cue Manager", 0);
      return 1;
    }
    const std::string prompt = "Remove cue " + row->cue_key + " (" + row->character +
      ")?\n\nRemaining cues will be renumbered and cue regions and audio will be rebuilt.";
    if (show_message(hwnd, prompt.c_str(), "ReaADR Cue Manager", MB_YESNO | MB_ICONWARNING) == IDYES) {
      std::string error;
      if (g_controller->remove_selected(error)) refresh_rows();
      else if (!error.empty()) show_message(nullptr, error.c_str(), "ReaADR Cue Manager", 0);
    }
    return 1;
  }
  if (message == WM_COMMAND && LOWORD(wparam) == kApplyEdit) {
    if (g_controller) {
      const auto cue_id = cue_editor_text(hwnd, kEditCueId);
      const auto character = cue_editor_text(hwnd, kEditCharacter);
      const auto dialogue = cue_editor_text(hwnd, kEditDialogue);
      const auto notes = cue_editor_text(hwnd, kEditNotes);
      const auto type = cue_editor_text(hwnd, kEditType);
      const auto start = cue_editor_text(hwnd, kEditStart);
      const auto end = cue_editor_text(hwnd, kEditEnd);
      const auto status = cue_editor_text(hwnd, kEditStatus);
      core::CueManagerEditOptions edit;
      edit.new_cue_key = cue_id; edit.new_character = character;
      edit.dialogue = dialogue; edit.dialogue_set = true;
      edit.notes = notes; edit.notes_set = true;
      edit.cue_type = type; edit.status = status;
      edit.start_time = start; edit.end_time = end;
      std::string error;
      if (g_controller->edit_selected(edit, error)) refresh_rows();
      else if (!error.empty()) show_message(nullptr, error.c_str(), "ReaADR Cue Manager", 0);
    }
    return 1;
  }
  if (message == WM_COMMAND && (LOWORD(wparam) == kPrevious || LOWORD(wparam) == kNext)) {
    if (g_controller) {
      const bool moved = LOWORD(wparam) == kNext ? g_controller->navigate_next() : g_controller->navigate_previous();
      if (moved) refresh_rows();
      else if (!g_controller->view().error.empty())
        show_message(hwnd, g_controller->view().error.c_str(), "ReaADR Cue Manager", 0);
    }
    return 1;
  }
  return 0;
}

INT_PTR settings_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
  if (message == WM_INITDIALOG) {
    g_settings_window = hwnd;
    g_settings_tab = "import";
    const int quick_ids[] = {kQuickAction1, kQuickAction2, kQuickAction3, kQuickAction4};
    for (const auto& choice : core::manager_quick_action_choices())
      for (const int id : quick_ids)
        SendDlgItemMessage(hwnd, id, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(choice.c_str()));
    SendMessage(hwnd, WM_COMMAND, kTabImport, 0);
    update_settings_availability();
    return 1;
  }
  if (message == WM_CLOSE || (message == WM_COMMAND && LOWORD(wparam) == IDCANCEL)) {
    DestroyWindow(hwnd);
    return 1;
  }
  if (message == WM_DESTROY) {
    g_settings_window = nullptr;
    return 0;
  }
  if (message == WM_COMMAND && g_controller) {
    const int command = LOWORD(wparam);
    const char* tab = command == kTabImport ? "import" : command == kTabCues ? "cues" :
      command == kTabSession ? "session" : command == kTabReports ? "reports" :
      command == kTabOverlay ? "overlay" : command == kTabPreferences ? "preferences" :
      command == kTabHelp ? "help" : nullptr;
    if (tab) {
      g_settings_tab = tab;
      apply_tab_visibility(hwnd, g_settings_tab);
      update_tab_details(hwnd);
      update_overlay_controls(hwnd);
      update_quick_action_controls(hwnd);
      update_preference_controls(hwnd);
      for (const int id : {kTabImport, kTabCues, kTabSession, kTabReports,
                           kTabOverlay, kTabPreferences, kTabHelp})
        EnableWindow(GetDlgItem(hwnd, id), id != command);
      return 1;
    }
  }
  return cue_manager_proc(hwnd, message, wparam, lparam);
}

// SWELL's explicit-scale macro masks a flag that only macOS defines.
#pragma push_macro("SWELL_DLG_WS_DEFAULT_SCALING")
#ifndef SWELL_DLG_WS_DEFAULT_SCALING
#define SWELL_DLG_WS_DEFAULT_SCALING 0
#endif
SWELL_DEFINE_DIALOG_RESOURCE_BEGIN(kSettingsDialog, SWELL_DLG_WS_FLIPPED,
  "ReaADR Settings", 1064, 390, 1.0)
BEGIN
  PUSHBUTTON "Import", kTabImport, 16, 10, 72, 22
  PUSHBUTTON "Cues", kTabCues, 92, 10, 72, 22
  PUSHBUTTON "Sessions", kTabSession, 168, 10, 72, 22
  PUSHBUTTON "Reports", kTabReports, 244, 10, 72, 22
  PUSHBUTTON "Overlay", kTabOverlay, 320, 10, 72, 22
  PUSHBUTTON "Preferences", kTabPreferences, 396, 10, 92, 22
  PUSHBUTTON "Help", kTabHelp, 492, 10, 72, 22
  LTEXT "Cue sheets: CSV, TSV, TAB, TXT, or XLSX", kImportFormats, 16, 48, 265, 15
  PUSHBUTTON "Choose Cue Sheet...", kImportRun, 16, 70, 200, 24
  PUSHBUTTON "Preview Cue Sheet...", kImportPreview, 16, 100, 200, 24
  PUSHBUTTON "Import Selected Characters...", kImportSelected, 16, 130, 200, 24
  PUSHBUTTON "Update Existing Characters...", kImportUpdate, 16, 160, 200, 24
  PUSHBUTTON "Refresh Session", kCueRefresh, 16, 92, 140, 24
  PUSHBUTTON "Update Cues From Regions", kCueSync, 164, 92, 180, 24
  PUSHBUTTON "Check Session", kSessionValidate, 16, 92, 120, 24
  PUSHBUTTON "Refresh Session", kSessionRefresh, 142, 92, 120, 24
  PUSHBUTTON "Update From Regions", kSessionSync, 268, 92, 150, 24
  PUSHBUTTON "Generate From Markers/Regions", kSessionGenerate, 428, 92, 190, 24
  PUSHBUTTON "Adopt Existing Regions", kSessionAdoptLegacy, 16, 156, 180, 24
  PUSHBUTTON "Detect Dialogue", kSessionDetectDialogue, 628, 92, 130, 24
  PUSHBUTTON "Clear Character Cues", kSessionClear, 768, 92, 150, 24
  PUSHBUTTON "Character Filter", kSessionFilter, 928, 92, 120, 24
  PUSHBUTTON "Refresh Video Overlay", kOverlayRefresh, 16, 92, 160, 24
  PUSHBUTTON "Actor", kOverlayActor, 184, 92, 80, 24
  PUSHBUTTON "Engineer", kOverlayEngineer, 272, 92, 90, 24
  PUSHBUTTON "Studio", kOverlayStudio, 370, 92, 80, 24
  PUSHBUTTON "Minimal", kOverlayMinimal, 458, 92, 80, 24
  CHECKBOX "Enable video overlay", kOverlayEnabled, 16, 132, 180, 20
  CHECKBOX "Cue ID", kOverlayCueId, 16, 158, 120, 20
  CHECKBOX "Character", kOverlayCharacter, 144, 158, 120, 20
  CHECKBOX "Dialogue", kOverlayDialogue, 272, 158, 120, 20
  CHECKBOX "Status", kOverlayStatus, 400, 158, 100, 20
  CHECKBOX "Cue Timecode", kOverlayCueTimecode, 16, 184, 130, 20
  CHECKBOX "Project Timer", kOverlayProjectTimer, 154, 184, 130, 20
  CHECKBOX "Visual Cue", kOverlayVisualCue, 292, 184, 110, 20
  CHECKBOX "Direction", kOverlayDirection, 410, 184, 100, 20
  CHECKBOX "Cue Type", kOverlayCueType, 518, 184, 100, 20
  CHECKBOX "Streamer", kOverlayStreamer, 626, 184, 100, 20
  CHECKBOX "Flash", kOverlayFlash, 734, 184, 80, 20
  CHECKBOX "Metadata", kOverlayMetadata, 822, 184, 100, 20
  LTEXT "Text Backgrounds", kOverlayBackgroundLabel, 16, 214, 160, 16
  CHECKBOX "Cue ID", kOverlayBgCueId, 16, 236, 100, 20
  CHECKBOX "Character", kOverlayBgCharacter, 124, 236, 110, 20
  CHECKBOX "Cue Timecode", kOverlayBgCueTimecode, 242, 236, 130, 20
  CHECKBOX "Project Timer", kOverlayBgProjectTimer, 380, 236, 130, 20
  CHECKBOX "Dialogue", kOverlayBgDialogue, 518, 236, 100, 20
  CHECKBOX "Direction", kOverlayBgDirection, 626, 236, 100, 20
  CHECKBOX "Cue Type", kOverlayBgCueType, 734, 236, 100, 20
  CHECKBOX "Status", kOverlayBgStatus, 842, 236, 90, 20
  CHECKBOX "Metadata", kOverlayBgMetadata, 940, 236, 100, 20
  LTEXT "Text Color", kOverlayColorLabel, 16, 268, 90, 16
  PUSHBUTTON "White", kOverlayTextWhite, 112, 264, 80, 24
  PUSHBUTTON "Yellow", kOverlayTextYellow, 200, 264, 80, 24
  LTEXT "Metadata Fields (comma separated)", kOverlayMetadataLabel, 16, 298, 210, 16
  EDITTEXT kOverlayMetadataFields, 232, 294, 500, 20, ES_AUTOHSCROLL
  LTEXT "Preroll (seconds)", kOverlayPrerollLabel, 16, 328, 110, 16
  EDITTEXT kOverlayPreroll, 132, 324, 90, 20, ES_AUTOHSCROLL
  CHECKBOX "Include pre-roll each loop", kOverlayPrerollEachLoop, 232, 322, 180, 20
  PUSHBUTTON "Save Overlay Settings", kOverlaySaveSettings, 420, 320, 170, 24
  PUSHBUTTON "Reload Preferences", kPreferencesReload, 16, 92, 150, 24
  LTEXT "Quick Action 1", kQuickActionLabel1, 16, 132, 100, 16
  COMBOBOX kQuickAction1, 122, 128, 220, 100, CBS_DROPDOWNLIST | WS_VSCROLL
  LTEXT "Quick Action 2", kQuickActionLabel2, 16, 162, 100, 16
  COMBOBOX kQuickAction2, 122, 158, 220, 100, CBS_DROPDOWNLIST | WS_VSCROLL
  LTEXT "Quick Action 3", kQuickActionLabel3, 16, 192, 100, 16
  COMBOBOX kQuickAction3, 122, 188, 220, 100, CBS_DROPDOWNLIST | WS_VSCROLL
  LTEXT "Quick Action 4", kQuickActionLabel4, 16, 222, 100, 16
  COMBOBOX kQuickAction4, 122, 218, 220, 100, CBS_DROPDOWNLIST | WS_VSCROLL
  PUSHBUTTON "Save Quick Actions", kQuickActionSave, 360, 128, 160, 24
  CHECKBOX "Remember window layout", kPrefRememberLayout, 360, 168, 220, 20
  CHECKBOX "Show cue preview on hover", kPrefHoverPreview, 360, 194, 220, 20
  CHECKBOX "Show tooltips", kPrefTooltips, 360, 220, 160, 20
  CHECKBOX "Wrap cue navigation", kPrefNavigationWrap, 360, 246, 180, 20
  CHECKBOX "Open Cue Manager docked", kPrefAutoDock, 360, 272, 220, 20
  PUSHBUTTON "Save UI Preferences", kPrefSave, 360, 304, 160, 24
  PUSHBUTTON "Import Help", kHelpImport, 16, 92, 120, 24
  PUSHBUTTON "Cue Help", kHelpCues, 142, 92, 100, 24
  PUSHBUTTON "Overlay Help", kHelpOverlay, 248, 92, 110, 24
  PUSHBUTTON "Reports Help", kHelpReports, 364, 92, 110, 24
  PUSHBUTTON "Quick Actions", kHelpQuickActions, 480, 92, 120, 24
  LTEXT "Search Help", kHelpSearchLabel, 16, 132, 90, 16
  EDITTEXT kHelpSearch, 112, 128, 360, 20, ES_AUTOHSCROLL
  PUSHBUTTON "Search", kHelpSearchRun, 480, 126, 90, 24
  PUSHBUTTON "Session Summary", kReportsSummary, 16, 92, 140, 24
  PUSHBUTTON "Export Cue Sheet CSV", kReportsExport, 164, 92, 160, 24
  PUSHBUTTON "Export Timing Report", kReportsTiming, 332, 92, 160, 24
  PUSHBUTTON "Export Session Metadata", kReportsMetadata, 500, 92, 180, 24
  EDITTEXT kDetails, 16, 52, 1032, 20, ES_AUTOHSCROLL | ES_READONLY
  DEFPUSHBUTTON "Close", IDCANCEL, 958, 354, 90, 24
END
SWELL_DEFINE_DIALOG_RESOURCE_END(kSettingsDialog)
#pragma pop_macro("SWELL_DLG_WS_DEFAULT_SCALING")

SWELL_DEFINE_DIALOG_RESOURCE_BEGIN2(kDialog, SWELL_DLG_WS_FLIPPED,
  "ReaADR Tools - Cue Manager", 1180, 820)
BEGIN
  LTEXT "ReaADR Cue Manager", -1, 16, 12, 300, 16
  LTEXT "Search", kSearchLabel, 16, 42, 48, 14
  EDITTEXT kSearchFilter, 66, 40, 220, 20, ES_AUTOHSCROLL
  LTEXT "Character", -1, 294, 42, 68, 14
  EDITTEXT kCharacterFilter, 364, 40, 170, 20, ES_AUTOHSCROLL
  LTEXT "Status", -1, 542, 42, 48, 14
  COMBOBOX kStatusFilter, 592, 40, 145, 120, CBS_DROPDOWNLIST | WS_VSCROLL
  PUSHBUTTON "Apply", kApplyFilter, 745, 40, 58, 20
  PUSHBUTTON "Reset", kResetFilter, 807, 40, 58, 20
  LTEXT "Jump", -1, 878, 42, 38, 14
  EDITTEXT kJumpCueId, 918, 40, 130, 20, ES_AUTOHSCROLL
  PUSHBUTTON "Go", kJump, 1054, 40, 50, 20
  PUSHBUTTON "New Cue", kNewCue, 16, 70, 82, 20
  PUSHBUTTON "Dock", kDockButton, 390, 96, 82, 24
  PUSHBUTTON "Character Filter", kCueCharacterFilter, 16, 96, 118, 24
  CONTROL "Hide inactive regions", CueManagerFilterPanel::kHide, "Button", BS_AUTOCHECKBOX | WS_TABSTOP, 0, 0, 1, 1
  LTEXT "Character lanes", CueManagerFilterPanel::kLaneLabel, 0, 0, 1, 1
  LISTBOX CueManagerFilterPanel::kGroups, 0, 0, 1, 1, WS_VSCROLL | WS_BORDER | WS_TABSTOP
  LISTBOX CueManagerFilterPanel::kLanes, 0, 0, 1, 1, WS_VSCROLL | WS_BORDER | WS_TABSTOP
  PUSHBUTTON "Record Current Cue", kCueRecord, 884, 70, 140, 24
  PUSHBUTTON "Info Panel", kCueInfo, 1030, 70, 90, 24
  PUSHBUTTON "Add Cue", kAddCue, 104, 70, 82, 20
  PUSHBUTTON "Remove Cue", kRemoveCue, 192, 70, 96, 20
  PUSHBUTTON "Update Cues From Regions", kCueSync, 300, 70, 180, 20
  PUSHBUTTON "Refresh Session", kCueRefresh, 486, 70, 120, 20
  PUSHBUTTON "Columns", kColumns, 618, 70, 100, 20
  COMBOBOX CueManagerColumns::kChoice, 0, 0, 1, 1, CBS_DROPDOWNLIST | WS_VSCROLL
  PUSHBUTTON "-", CueManagerColumns::kLess, 0, 0, 1, 1
  LTEXT "", CueManagerColumns::kWidth, 0, 0, 1, 1
  PUSHBUTTON "+", CueManagerColumns::kMore, 0, 0, 1, 1
  PUSHBUTTON "Reset Columns", CueManagerColumns::kReset, 0, 0, 1, 1
  EDITTEXT kDetails, 16, 696, 1010, 20, ES_AUTOHSCROLL | ES_READONLY
  LTEXT "Cue ID", -1, 16, 730, 50, 14
  EDITTEXT kEditCueId, 70, 728, 120, 20, ES_AUTOHSCROLL
  LTEXT "Character", -1, 200, 730, 68, 14
  EDITTEXT kEditCharacter, 270, 728, 260, 20, ES_AUTOHSCROLL
  LTEXT "Dialogue", -1, 16, 756, 70, 14
  EDITTEXT kHoverPopup, 0, 0, 2, 2, ES_MULTILINE | ES_READONLY | WS_VSCROLL | WS_BORDER
  EDITTEXT kInlineEdit, 0, 0, 2, 2, ES_AUTOHSCROLL | WS_BORDER
  EDITTEXT kEditDialogue, 90, 754, 330, 20, ES_AUTOHSCROLL
  LTEXT "Notes", -1, 430, 756, 50, 14
  EDITTEXT kEditNotes, 480, 754, 330, 20, ES_AUTOHSCROLL
  LTEXT "Type", -1, 820, 756, 40, 14
  COMBOBOX kEditType, 860, 754, 100, 80, CBS_DROPDOWNLIST | WS_VSCROLL
  LTEXT "Start", -1, 16, 782, 50, 14
  EDITTEXT kEditStart, 70, 780, 120, 20, ES_AUTOHSCROLL
  LTEXT "End", -1, 200, 782, 40, 14
  EDITTEXT kEditEnd, 245, 780, 120, 20, ES_AUTOHSCROLL
  LTEXT "Status", -1, 380, 782, 50, 14
  COMBOBOX kEditStatus, 435, 780, 180, 80, CBS_DROPDOWNLIST | WS_VSCROLL
  PUSHBUTTON "Apply Edit", kApplyEdit, 630, 778, 100, 24
  LTEXT "Cues", kCueHeader, 16, 98, 1124, 14
  CONTROL "", kRows, "SysListView32", LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP | WS_BORDER, 16, 114, 1124, 578
  PUSHBUTTON "Previous", kPrevious, 740, 778, 90, 24
  PUSHBUTTON "Next", kNext, 836, 778, 90, 24
  DEFPUSHBUTTON "Close", IDCANCEL, 1050, 778, 90, 24
END
SWELL_DEFINE_DIALOG_RESOURCE_END2(kDialog)

#endif
}

} // namespace reaadr::ui
