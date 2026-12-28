#include "cue_manager_controller.hpp"
#include "cue_manager_ui_contract.hpp"
#include "character_filter_window.hpp"
#include "reaadr_reaper/character_filter_command.hpp"
#include "reaadr_reaper/cue_info_command.hpp"
#include "reaadr_reaper/dialogue_detection_command.hpp"
#include "reaadr_reaper/marker_cue_generation_command.hpp"
#include "reaadr_reaper/recording_command.hpp"

#include "reaadr_core/domain_utils.hpp"
#include "reaadr_core/render_plan.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>
#include <utility>

namespace reaadr::ui {
namespace {
constexpr const char* kManagerLaunchTabKey = "ui.manager.launch_tab";
constexpr const char* kCanonicalSessionRequired =
  "Create a ReaADR session from Session Tools or Import before editing cues.";
}

CueManagerController::CueManagerController(reaper::ManagerViewApplicationService& service,
                                           reaper::CueManagerMutationService& mutations,
                                           core::ProjectStateStore& project_state,
                                           reaper::CueNavigationApi navigation_api,
                                           std::function<void(const std::string&, bool, const std::string&, const std::string&)> trigger_import,
                                           std::function<void(const std::string&)> trigger_action,
                                           std::function<bool(std::string*)> refresh_overlay,
                                           core::GlobalStateStore* global_state,
                                           std::function<double()> frame_rate, ReaProject* project)
  : refresh_overlay_(std::move(refresh_overlay)), service_(service), mutations_(mutations), project_state_(project_state),
    global_state_(global_state), navigation_api_(navigation_api), frame_rate_(std::move(frame_rate)), project_(project), trigger_import_(std::move(trigger_import)),
    trigger_action_(std::move(trigger_action)) {}

bool CueManagerController::reload(bool opening)
{
  const auto launch_tab = project_state_.read(
    core::SessionModelRepository::kNamespace, kManagerLaunchTabKey);
  if (launch_tab && !launch_tab.value.empty() && core::is_manager_tab(launch_tab.value)) {
    if (!project_state_.write(core::SessionModelRepository::kNamespace,
                              kManagerLaunchTabKey, "")) {
      view_.error = "Could not consume the pending Manager launch tab.";
      return false;
    }
    requested_tab_ = launch_tab.value;
  }

  opening = opening || view_.revision.empty();
  if (opening) {
    selected_key_.clear();
  } else if (view_.canonical()) {
    core::CueSelectionRepository selections(project_state_);
    const auto selection = selections.load();
    if (!selection) { view_.error = selection.error; return false; }
    if (selection.state.manager_selected_cue_key != view_.persisted_selection)
      selected_key_ = selection.state.manager_selected_cue_key;
  }
  options_.selected_cue_key = selected_key_;
  const auto loaded = service_.load(options_, requested_tab_);
  if (!loaded) { view_.error = loaded.error; return false; }
  view_ = loaded.view;
  auto& rows = view_.cues.rows;
  if (rows.empty()) {
    selected_key_.clear();
    view_.cues.selected_cue_key.clear();
    return true;
  }

  auto selected = rows.end();
  if (opening && navigation_api_.selected_region_cue_key) {
    const auto region_key = navigation_api_.selected_region_cue_key();
    selected = std::find_if(rows.begin(), rows.end(), [&](const auto& row) {
      return !region_key.empty() &&
        (row.cue_key == region_key || core::render_cue_key({{"id", row.cue_key}}) == region_key);
    });
  }
  if (selected == rows.end())
    selected = std::find_if(rows.begin(), rows.end(), [](const auto& row) { return row.selected; });
  if (opening && selected == rows.end()) {
    const int play_state = navigation_api_.get_play_state ? navigation_api_.get_play_state() : 0;
    const double position = (play_state & 1) && navigation_api_.get_play_position
      ? navigation_api_.get_play_position()
      : navigation_api_.get_cursor_position ? navigation_api_.get_cursor_position() : 0.0;
    for (auto row = rows.begin(); row != rows.end(); ++row) {
      const auto start = core::parse_timecode(row->start_time, 24.0);
      const auto end = core::parse_timecode(row->end_time, 24.0);
      if (start && end && *start.seconds <= position && position <= *end.seconds) {
        selected = row;
        break;
      }
    }
  }
  if (selected == rows.end()) selected = rows.begin();
  selected_key_ = selected->cue_key;
  view_.cues.selected_cue_key = selected_key_;
  for (auto& row : rows) row.selected = row.cue_key == selected_key_;
  return true;
}

bool CueManagerController::reload_if_project_changed(bool& changed)
{
  changed = false;
  core::SessionModelRepository sessions(project_state_);
  const auto revision = sessions.revision();
  if (!revision) { view_.error = revision.error; return false; }
  if (!view_.canonical()) {
    changed = view_.revision != std::to_string(revision.revision) ||
      service_.preview_changed();
    return !changed || reload();
  }
  core::CharacterFilterRepository filters(project_state_);
  const auto filter = filters.load();
  if (!filter) { view_.error = filter.error; return false; }
  core::CueSelectionRepository selections(project_state_);
  const auto selection = selections.load();
  if (!selection) { view_.error = selection.error; return false; }
  changed = view_.revision != std::to_string(revision.revision) ||
    view_.character_filter_selection != filter.state.encoded_selection ||
    view_.hide_inactive_regions != filter.state.hide_inactive_regions ||
    view_.persisted_selection != selection.state.manager_selected_cue_key;
  if (!changed && filter.state.enabled()) {
    core::OverlaySettingsRepository overlays(project_state_);
    const auto overlay = overlays.load();
    if (!overlay) { view_.error = overlay.error; return false; }
    changed = view_.preferences.overlay.preroll_seconds != overlay.settings.preroll_seconds;
  }
  return !changed || reload();
}

void CueManagerController::trigger_import(const std::string& mapping, bool preview,
                                          const std::string& mode, const std::string& characters)
{
  view_.error.clear();
  if (!trigger_import_) {
    view_.error = "The native cue-sheet import workflow is unavailable.";
    return;
  }
  const std::string revision = view_.revision;
  trigger_import_(mapping, preview, mode, characters);
  if (!preview && reload() && revision != view_.revision) set_tab("cues");
}

bool CueManagerController::save_preferences(
  const std::vector<std::pair<std::string, std::string>>& updates)
{
  core::ManagerPreferencesRepository preferences(project_state_, global_state_);
  const auto loaded = preferences.load();
  if (!loaded) { view_.error = loaded.error; return false; }
  auto next = loaded.preferences;
  for (const auto& update : updates) {
    const auto changed = core::update_manager_preferences(next, update.first, update.second);
    if (!changed) { view_.error = changed.error; return false; }
    next = changed.preferences;
  }
  const auto saved = preferences.save(next);
  if (!saved) { view_.error = saved.error; return false; }
  if (view_.canonical() && refresh_overlay_) {
    std::string error;
    if (!refresh_overlay_(&error)) {
      view_.error = error.empty() ? "Preferences were saved, but the overlay could not be refreshed." : error;
      return false;
    }
  }
  return reload();
}

void CueManagerController::trigger_action(const std::string& action)
{
  view_.error.clear();
  if (!view_.canonical() &&
      (action == "record_cue" || action == "cue_info" || action == "character_filter" ||
       action == "refresh_session" || action == "sync_regions" ||
       action == "refresh_overlay" || action == "clear_character_cues")) {
    view_.error = kCanonicalSessionRequired;
    return;
  }
  if (action == "validate_session") {
    core::SessionModelRepository sessions(project_state_);
    const auto loaded = sessions.load();
    if (!loaded) { view_.error = core::session_load_error_message(loaded); return; }
    reload(); return;
  }
  if (action == "adopt_legacy_project") {
    const auto adopted = reaper::run_legacy_project_adoption_command();
    if (!adopted) view_.error = adopted.error; else if (!adopted.cancelled) reload();
    return;
  }
  if (action == "generate_cues") {
    const auto generated = reaper::run_marker_cue_generation_command();
    if (!generated) view_.error = generated.error; else if (!generated.cancelled) reload();
    return;
  }
  if (action == "detect_dialogue") {
    const auto detected = reaper::run_dialogue_detection_command();
    if (!detected) view_.error = detected.error; else if (!detected.cancelled) reload();
    return;
  }
  if (action == "cue_info" || action == "record_cue") {
    if (const auto* row = selected_row()) {
      if (!reaper::select_manager_cue(project_state_, row->cue_key, refresh_overlay_, view_.error)) return;
      view_.persisted_selection = row->cue_key;
    }
    const bool opened = action == "cue_info" ? reaper::run_native_cue_info_command()
                                             : reaper::run_native_record_cue_command();
    if (!opened) view_.error = action == "cue_info" ? "The native Cue Info window could not be opened."
                                                   : "The native Record Cue workflow could not be opened.";
    else reload();
    return;
  }
  if (action == "character_filter") {
    if (!show_character_filter_window(*this)) {
      if (view_.error.empty()) view_.error = "The native character filter window could not be opened.";
      return;
    }
    reload(); return;
  }
  if (action == "refresh_overlay") {
    if (!refresh_overlay_) { view_.error = "The native overlay refresh workflow is unavailable."; return; }
    std::string error;
    if (!refresh_overlay_(&error)) { view_.error = error.empty() ? "The native overlay could not be refreshed." : error; return; }
    reload(); return;
  }
  if (action == "preferences") { requested_tab_ = "preferences"; reload(); return; }
  if (action.rfind("overlay_profile:", 0) == 0) {
    save_preferences({{"overlay_profile", action.substr(16)}}); return;
  }
  if (action.rfind("overlay_toggle:", 0) == 0) {
    const std::string key = action.substr(15);
    core::ManagerPreferencesRepository preferences(project_state_, global_state_);
    const auto loaded = preferences.load();
    if (!loaded) { view_.error = loaded.error; return; }
    const auto current = core::update_manager_preferences(loaded.preferences, key, "1");
    if (!current) { view_.error = current.error; return; }
    const bool enabled = current.preferences == loaded.preferences;
    save_preferences({{key, enabled ? "0" : "1"}}); return;
  }
  if (action.rfind("overlay_text_color:", 0) == 0) {
    save_preferences({{"text_color", action.substr(19)}}); return;
  }
  if (action.rfind("overlay_settings:", 0) == 0) {
    const std::string value = action.substr(17);
    const auto separator = value.rfind('|');
    if (separator == std::string::npos) { view_.error = "Overlay settings are malformed."; return; }
    save_preferences({{"metadata_fields", value.substr(0, separator)},
                      {"preroll_seconds", value.substr(separator + 1)}}); return;
  }
  if (action.rfind("quick_actions:", 0) == 0) {
    std::stringstream values(action.substr(14));
    std::vector<std::pair<std::string, std::string>> updates;
    std::string value;
    for (int slot = 1; slot <= 4 && std::getline(values, value, ','); ++slot)
      updates.emplace_back("quick_action_" + std::to_string(slot), value);
    if (updates.size() != 4) { view_.error = "Four Quick Action values are required."; return; }
    save_preferences(updates); return;
  }
  if (action.rfind("preference_toggles:", 0) == 0) {
    std::stringstream values(action.substr(19));
    std::vector<std::pair<std::string, std::string>> updates;
    std::string entry;
    while (std::getline(values, entry, ',')) {
      const auto equals = entry.find('=');
      if (equals == std::string::npos) { view_.error = "Manager preference values are malformed."; return; }
      updates.emplace_back(entry.substr(0, equals), entry.substr(equals + 1));
    }
    save_preferences(updates); return;
  }
  if (trigger_action_) { trigger_action_(action); return; }
  view_.error = "The requested native Cue Manager action is unavailable: " + action;
}

bool CueManagerController::set_tab(const std::string& tab)
{
  requested_tab_ = core::normalize_manager_tab(tab);
  return reload();
}

bool CueManagerController::set_filters(const std::string& query, const std::string& character, const std::string& status)
{
  options_.query = query; options_.character = character; options_.status = status; return reload();
}

core::WindowLayout CueManagerController::load_window_layout() const
{
  core::WindowLayoutRepository layouts(const_cast<core::ProjectStateStore&>(project_state_), "cue_manager", 1180, 820);
  return layouts.load().layout;
}

bool CueManagerController::save_window_layout(const core::WindowLayout& layout)
{ core::WindowLayoutRepository layouts(project_state_, "cue_manager", 1180, 820); return layouts.save(layout); }

core::CharacterFilterCatalogResult CueManagerController::character_filter_catalog() const
{ return reaper::load_native_character_filter_catalog(project_); }

core::CharacterFilterLoadResult CueManagerController::character_filter_state() const
{ core::CharacterFilterRepository filters(project_state_); return filters.load(); }

bool CueManagerController::apply_character_filter(const std::vector<std::string>& tokens, bool hide_inactive_regions, std::string& error)
{
  if (!view_.canonical()) { error = kCanonicalSessionRequired; return false; }
  error.clear(); const auto result = reaper::apply_native_character_filter_tokens(tokens, hide_inactive_regions, project_);
  if (!result) { error = result.error; view_.error = result.error; return false; }
  if (refresh_overlay_) { std::string overlay_error; if (!refresh_overlay_(&overlay_error)) { error = overlay_error.empty() ? "The character filter was applied, but the overlay could not be refreshed." : overlay_error; view_.error = error; return false; } }
  if (reload()) return true;
  error = view_.error;
  return false;
}

bool CueManagerController::show_all_character_filter(bool hide_inactive_regions, std::string& error)
{ return apply_character_filter({}, hide_inactive_regions, error); }

bool CueManagerController::toggle_character_filter_group(const std::string& character, bool hide_inactive_regions, std::string& error)
{
  const auto catalog = character_filter_catalog(); if (!catalog) { error = catalog.error; view_.error = error; return false; }
  return apply_character_filter(core::toggle_character_filter_group(catalog, character), hide_inactive_regions, error);
}

bool CueManagerController::toggle_character_filter_target(const std::string& target_key, bool hide_inactive_regions, std::string& error)
{
  const auto catalog = character_filter_catalog(); if (!catalog) { error = catalog.error; view_.error = error; return false; }
  return apply_character_filter(core::toggle_character_filter_target(catalog, target_key), hide_inactive_regions, error);
}

std::string CueManagerController::cue_list_summary() const
{
  const char* source = "session";
  switch (view_.source) {
    case core::CueManagerSource::session: break;
    case core::CueManagerSource::regions: source = "project regions"; break;
    case core::CueManagerSource::markers: source = "project markers"; break;
    case core::CueManagerSource::empty: source = "project"; break;
  }
  std::string summary = std::string("Source: ") + source + " | Cues: " +
    std::to_string(view_.cues.rows.size());
  if (!view_.canonical()) summary += std::string(" | ") + preview_message();
  return summary;
}

std::string CueManagerController::selected_cue_summary() const
{
  const auto* row = selected_row();
  if (!row) return "No cue selected";
  const double rate = display_frame_rate();
  const double start = core::parse_timecode(row->start_time, rate).seconds.value_or(0.0);
  const double end = core::parse_timecode(row->end_time, rate).seconds.value_or(0.0);
  std::ostringstream summary;
  summary.imbue(std::locale::classic());
  summary << "Cue " << row->cue_key << "  |  " << row->character << "  |  "
          << (row->status.empty() ? "Not Recorded" : row->status) << "  |  "
          << std::fixed << std::setprecision(2) << (std::max)(0.0, end - start) << 's';
  return summary.str();
}

const char* CueManagerController::preview_message() const
{
  switch (view_.source) {
    case core::CueManagerSource::regions:
      return "Project regions (read-only). Use Session > Adopt Existing Regions to edit.";
    case core::CueManagerSource::markers:
      return "Project markers (read-only). Use Session > Generate Cues From Markers/Regions to edit.";
    case core::CueManagerSource::empty:
      return "No session, regions, or markers. Import a cue sheet to get started.";
    case core::CueManagerSource::session:
      return "";
  }
  return "";
}

double CueManagerController::display_frame_rate() const
{
  const double rate = frame_rate_ ? frame_rate_() : 24.0;
  return std::isfinite(rate) && rate > 0.0 ? rate : 24.0;
}

std::string CueManagerController::column_heading(const core::CueManagerColumn& column) const
{
  return column.label + (column.key == options_.sort_key
    ? (options_.sort_ascending ? " ^" : " v") : "");
}

bool CueManagerController::sort_by(const std::string& key)
{ if (!core::is_cue_manager_sort_key(key)) return false; options_.sort_ascending = options_.sort_key == key ? !options_.sort_ascending : true; options_.sort_key = key; return reload(); }

bool CueManagerController::select_index(int index, bool jump)
{
  if (index < 0 || static_cast<std::size_t>(index) >= view_.cues.rows.size()) return false;
  const auto& row = view_.cues.rows[static_cast<std::size_t>(index)];
  const std::string key = row.cue_key;
  if (!view_.canonical()) {
    view_.error.clear();
    if (jump) {
      const auto time = core::parse_timecode(row.start_time, display_frame_rate());
      if (!time || !navigation_api_.set_edit_cursor_position) {
        view_.error = "Could not navigate to the project marker or region.";
        return false;
      }
      navigation_api_.set_edit_cursor_position(*time.seconds, true, false);
    }
  } else if (jump) {
    core::SessionModelRepository sessions(project_state_);
    core::CueSelectionRepository selections(project_state_);
    reaper::CueNavigationService navigation(sessions, selections, navigation_api_, refresh_overlay_);
    const auto result = navigation.navigate_to_id(key);
    if (!result) { view_.error = result.error; return false; }
    view_.error.clear();
  } else if (!reaper::select_manager_cue(project_state_, key, refresh_overlay_, view_.error)) {
    return false;
  }
  if (view_.canonical()) view_.persisted_selection = key;
  selected_key_ = key; view_.cues.selected_cue_key = key;
  for (std::size_t i = 0; i < view_.cues.rows.size(); ++i) view_.cues.rows[i].selected = static_cast<int>(i) == index;
  return true;
}

bool CueManagerController::toggle_transport() const
{
  return navigation_api_.toggle_transport && navigation_api_.toggle_transport();
}

bool CueManagerController::edit_cell(const std::string& cue_key, const std::string& revision,
                                     const std::string& column, const std::string& value,
                                     std::string& error)
{
  if (!view_.canonical()) { error = kCanonicalSessionRequired; return false; }
  core::SessionModelRepository sessions(project_state_);
  const auto current = sessions.revision();
  if (!current) { error = current.error; return false; }
  if (std::to_string(current.revision) != revision) {
    error = "The session changed while this cue was being edited. Reopen the cell and try again.";
    return false;
  }

  core::CueManagerEditOptions edit;
  edit.cue_key = cue_key;
  if (column == "id") edit.new_cue_key = value;
  else if (column == "character") edit.new_character = value;
  else if (column == "start_time") edit.start_time = value;
  else if (column == "end_time") edit.end_time = value;
  else if (column == "status") edit.status = value;
  else if (column == "cue_type") edit.cue_type = value;
  else if (column == "line") { edit.dialogue = value; edit.dialogue_set = true; }
  else if (column == "notes") { edit.notes = value; edit.notes_set = true; }
  else { error = "This cue column cannot be edited."; return false; }
  if (value.empty() && !edit.dialogue_set && !edit.notes_set) {
    error = "This cue field cannot be empty.";
    return false;
  }
  if (selected_key_ != cue_key) edit.selection_after_edit = selected_key_;
  const auto result = mutations_.edit(edit);
  if (!result) { error = result.error; return false; }
  if (edit.selection_after_edit.empty())
    selected_key_ = edit.new_cue_key.empty() ? cue_key : edit.new_cue_key;
  if (!reload()) { error = view_.error; return false; }
  return true;
}

bool CueManagerController::navigate_keyboard(bool next)
{
  return navigate_displayed_row(next, view_.preferences.navigation_wrap);
}

bool CueManagerController::navigate_next() { return navigate_displayed_row(true); }
bool CueManagerController::navigate_previous() { return navigate_displayed_row(false); }

bool CueManagerController::navigate_displayed_row(bool next, bool wrap)
{
  const auto* target = core::adjacent_cue_manager_row(view_.cues, next, wrap); if (!target) return false;
  if (!view_.canonical())
    return select_index(static_cast<int>(target - view_.cues.rows.data()), true);
  core::SessionModelRepository sessions(project_state_); core::CueSelectionRepository selections(project_state_);
  reaper::CueNavigationService navigation(sessions, selections, navigation_api_, refresh_overlay_);
  const auto result = navigation.navigate_to_id(target->cue_key); if (!result) { view_.error = result.error; return false; }
  selected_key_ = result.cue.cue_key; return reload();
}

bool CueManagerController::navigate_to_id(const std::string& cue_id, std::string& error)
{
  const auto first = cue_id.find_first_not_of(" \t\r\n");
  const auto last = cue_id.find_last_not_of(" \t\r\n");
  const std::string key = first == std::string::npos ? std::string{} : cue_id.substr(first, last - first + 1);
  const auto& rows = view_.cues.rows;
  const auto row = std::find_if(rows.begin(), rows.end(), [&](const auto& item) {
    return item.cue_key == key;
  });
  if (row == rows.end()) {
    error = key.empty() ? "Enter a cue ID." : "Cue not found in the displayed list: " + key;
    return false;
  }
  error.clear();
  if (select_index(static_cast<int>(row - rows.begin()), true)) return true;
  error = view_.error;
  return false;
}

bool CueManagerController::edit_selected(const core::CueManagerEditOptions& edit, std::string& error)
{
  if (!view_.canonical()) { error = kCanonicalSessionRequired; return false; }
  core::CueManagerEditOptions options = edit; options.cue_key = selected_key_; const auto result = mutations_.edit(options);
  if (!result) { error = result.error; return false; } if (!options.new_cue_key.empty()) selected_key_ = options.new_cue_key;
  project_state_.write(core::SessionModelRepository::kNamespace, "manager_selected_cue_key", selected_key_); return reload();
}

core::CueManagerAddOptions CueManagerController::default_add_options() const
{
  core::CueManagerAddOptions options; core::SessionModelRepository sessions(project_state_); const core::SessionLoadResult loaded = sessions.load();
  options.cue_key = loaded ? core::next_cue_manager_id(loaded.model) : std::to_string(view_.total_cues + 1);
  double position = 0.0; const int play_state = navigation_api_.get_play_state ? navigation_api_.get_play_state() : 0;
  if ((play_state & 1) != 0 && navigation_api_.get_play_position) position = navigation_api_.get_play_position(); else if (navigation_api_.get_cursor_position) position = navigation_api_.get_cursor_position();
  std::ostringstream start, end; start << std::fixed << std::setprecision(3) << position; end << std::fixed << std::setprecision(3) << position + 2.0;
  options.start_time = start.str(); options.end_time = end.str(); return options;
}

bool CueManagerController::add_cue(const core::CueManagerAddOptions& cue, std::string& error)
{
  if (!view_.canonical()) { error = kCanonicalSessionRequired; return false; }
  const auto result = mutations_.add(cue);
  if (!result) { error = result.error; return false; }

  // The mutation already persisted paired selection and refreshed the overlay.
  // Move only the cursor after the render transaction has committed.
  const auto start = result.mutation.affected_cue.find("start_time");
  if (start != result.mutation.affected_cue.end() && navigation_api_.set_edit_cursor_position) {
    const auto timing = core::parse_timecode(start->second, display_frame_rate());
    if (timing) navigation_api_.set_edit_cursor_position(*timing.seconds, true, false);
  }
  selected_key_ = result.mutation.selected_cue_key;
  options_.query.clear();
  options_.character.clear();
  options_.status.clear();
  if (!reload()) { error = view_.error; return false; }
  return true;
}

bool CueManagerController::remove_selected(std::string& error)
{
  if (!view_.canonical()) { error = kCanonicalSessionRequired; return false; }
  if (selected_key_.empty()) { error = "Select a cue before removing it."; return false; }
  auto options = options_;
  options.project_filter = view_.character_filter_selection;
  options.preroll_seconds = view_.preferences.overlay.preroll_seconds;
  const auto result = mutations_.remove(selected_key_, &options);
  if (!result) { error = result.error; return false; }
  selected_key_ = result.mutation.selected_cue_key; return reload();
}

const core::CueManagerRow* CueManagerController::selected_row() const
{ for (const auto& row : view_.cues.rows) if (row.selected) return &row; return nullptr; }

} // namespace reaadr::ui
