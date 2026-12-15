#include "manager_view_application_service.hpp"

#include "reaadr_core/character_filter.hpp"
#include "reaadr_core/cue_navigation.hpp"
#include "reaadr_core/lane_assignment.hpp"
#include "reaadr_core/render_plan.hpp"

#include <algorithm>

namespace reaadr::reaper {

bool ManagerViewApplicationService::preview_changed() const
{
  if (!preview_) return false;
  // Scripted marker edits can leave REAPER's project change count unchanged.
  const auto snapshot = preview_();
  return !snapshot || snapshot.sources != preview_sources_;
}

ManagerViewLoadResult ManagerViewApplicationService::load(
  const core::CueManagerViewOptions& options, const std::string& requested_tab) const
{
  ManagerViewLoadResult result;
  core::SessionModelRepository sessions(project_state_);
  const auto session = sessions.load();
  if (!session && (session.error != core::SessionLoadError::missing || !preview_)) {
    result.error = core::session_load_error_message(session);
    return result;
  }
  core::ManagerPreferencesRepository preferences(project_state_, global_state_);
  const auto loaded_preferences = preferences.load();
  if (!loaded_preferences) { result.error = loaded_preferences.error; return result; }
  const auto revision = sessions.revision();
  if (!revision) { result.error = revision.error; return result; }
  if (!session) {
    auto snapshot = preview_();
    if (!snapshot) { result.error = snapshot.error; return result; }
    auto preview = core::build_legacy_cue_preview(snapshot.sources);
    // Reuse the table projection with a temporary model. The preview has no
    // repository writer and never supplies input to a canonical mutation.
    core::SessionModel projection;
    projection.session["session_id"] = "project-marker-preview";
    projection.cues = std::move(preview.cues);
    result.view = core::build_manager_view_model(
      projection, loaded_preferences.preferences, options, std::to_string(revision.revision), requested_tab);
    result.view.source = preview.source;
    preview_sources_ = std::move(snapshot.sources);
    result.error = result.view.error;
    return result;
  }

  core::CueManagerViewOptions effective_options = options;
  core::CueSelectionRepository selections(project_state_);
  const auto selection = selections.load();
  if (!selection) { result.error = selection.error; return result; }
  if (effective_options.selected_cue_key.empty())
    effective_options.selected_cue_key = selection.state.manager_selected_cue_key;

  core::CharacterFilterRepository filters(project_state_);
  const auto filter = filters.load();
  if (!filter) { result.error = filter.error; return result; }
  result.view = core::build_manager_view_model(
    session.model, loaded_preferences.preferences, effective_options,
    std::to_string(revision.revision), requested_tab);
  result.view.character_filter_selection = filter.state.encoded_selection;
  result.view.hide_inactive_regions = filter.state.hide_inactive_regions;
  result.view.persisted_selection = selection.state.manager_selected_cue_key;
  if (filter.state.enabled()) {
    const auto lanes = core::assign_character_lanes(
      session.model.cues, loaded_preferences.preferences.overlay.preroll_seconds);
    if (!lanes) { result.error = lanes.error; return result; }
    auto& rows = result.view.cues.rows;
    rows.erase(std::remove_if(rows.begin(), rows.end(), [&](const auto& row) {
      return !core::character_lane_is_active(
        filter.state, core::render_character_name(session.model.cues[row.model_index]),
        lanes.lanes[row.model_index]);
    }), rows.end());
  }
#ifdef REAADR_LEGACY_MANAGER_TEST_COMPAT
  core::ManagerWindowLayoutRepository legacy_layout(project_state_);
  const auto loaded_layout = legacy_layout.load(true);
  if (loaded_layout) result.layout = loaded_layout.layout;
#endif
  result.error = result.view.error;
  return result;
}

} // namespace reaadr::reaper
