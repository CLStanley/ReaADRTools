#define REAPERAPI_MINIMAL
#define REAPERAPI_WANT_GetCursorPosition
#define REAPERAPI_WANT_GetPlayPosition
#define REAPERAPI_WANT_GetPlayState
#define REAPERAPI_WANT_GetProjExtState
#define REAPERAPI_WANT_SetEditCurPos
#define REAPERAPI_WANT_SetProjExtState

#include "cue_info_command.hpp"

#include "native_host_services.hpp"
#include "native_runtime.hpp"
#include "overlay_refresh_adapter.hpp"
#include "recording_command.hpp"
#include "project_state.hpp"
#include "../app/cue_info_application_service.hpp"
#include "../app/cue_manager_application_service.hpp"
#include "../app/overlay_application_service.hpp"
#include "../app/recording_target_application_service.hpp"
#include "../reaadr_core/event_log.hpp"
#include "../reaadr_core/manager_preferences.hpp"
#include "../reaadr_core/model_repository.hpp"
#include "../reaadr_core/overlay_settings.hpp"
#include "../reaadr_ui/cue_info_controller.hpp"
#include "../reaadr_ui/cue_info_window.hpp"

#include <reaper_plugin.h>
#include <reaper_plugin_functions.h>

#include <memory>

namespace reaadr::reaper {
namespace {

double command_frame_rate()
{
  return native_project_frame_rate(nullptr);
}

OverlaySelectionInput empty_overlay_selection()
{
  return {};
}

bool refresh_overlay_application(OverlayApplicationService& overlay,
                                 std::string* error)
{
  const auto refreshed = overlay.refresh();
  if (!refreshed && error) *error = refreshed.error;
  return static_cast<bool>(refreshed);
}

SessionRenderOptions make_cue_info_render_options(OverlayApplicationService& overlay,
                                                   ReaProject* project)
{
  SessionRenderOptions options;
  options.cue_audio_path = native_project_cue_audio_path(project);
  options.event.source = "native_cue_info";
  options.refresh_overlay = [&overlay](std::string* error) {
    return refresh_overlay_application(overlay, error);
  };
  return options;
}

struct CueInfoWindowSession {
  ReaProject* project;
  ProjectStateStore project_state;
  core::SessionModelRepository sessions;
  core::EventLogRepository event_log;
  core::CharacterFilterRepository filters;
  core::OverlaySettingsRepository overlay_settings;
  core::CueSelectionRepository selections;
  core::ManagerPreferencesRepository preferences;
  RecordingTargetApplicationService targets;
  CueInfoApplicationService info;
  OverlayApplicationService overlay;
  SessionRenderService renderer;
  SessionRenderOptions render_options;
  CueManagerApplicationService mutations;
  CueNavigationApi navigation_api;
  ui::CueInfoController controller;

  explicit CueInfoWindowSession(ReaProject* bound_project)
    : project(bound_project),
      project_state(bound_project, {GetProjExtState, SetProjExtState}),
      sessions(project_state),
      event_log(project_state),
      filters(project_state),
      overlay_settings(project_state),
      selections(project_state),
      preferences(project_state),
      targets(sessions, selections, filters, overlay_settings),
      info(targets, bound_project, native_cue_take_count_api()),
      overlay(sessions, overlay_settings, selections, filters, project_state,
              {[bound_project]() { return native_project_frame_rate(bound_project); },
               empty_overlay_selection,
               [bound_project](const core::OverlayRefreshOptions& options, std::string* error) {
                 const auto refreshed = refresh_generated_overlay_transactionally(
                   bound_project, native_overlay_refresh_api(), native_transaction_api(), options,
                   "ReaADR: refresh Cue Info overlay");
                 if (!refreshed && error) *error = refreshed.error;
                 return static_cast<bool>(refreshed);
               }}),
      renderer(sessions, event_log, filters, overlay_settings, project_state, bound_project,
               native_track_region_api(), native_ruler_lane_api(), native_cue_audio_api(),
               native_transaction_api()),
      render_options(make_cue_info_render_options(overlay, bound_project)),
      mutations(sessions, selections, renderer, render_options,
                {native_utc_timestamp, command_frame_rate}),
      navigation_api{GetPlayState, GetPlayPosition, GetCursorPosition, SetEditCurPos},
      controller(info, mutations, sessions, selections, preferences, project_state, navigation_api,
                 render_options.refresh_overlay,
                 []() { return run_native_record_cue_command(); },
                 {native_play_state, native_play_position, native_cursor_position, command_frame_rate})
  {
  }
};

std::unique_ptr<CueInfoWindowSession> g_cue_info_session;

} // namespace

bool run_native_cue_info_command()
{
  // Cue Info owns project ext-state repositories, render services, take-count
  // reads, and window preferences for exactly one project. Bind that graph to a
  // concrete ReaProject so reopening the persistent window after a tab switch
  // cannot continue mutating the previous project's state.
  ReaProject* project = active_reaper_project();
  if (!project) return false;

  if (g_cue_info_session && g_cue_info_session->project != project) {
    if (!shutdown_native_cue_info_command()) return false;
  }

  if (!g_cue_info_session)
    g_cue_info_session = std::make_unique<CueInfoWindowSession>(project);

  if (ui::show_cue_info_window(g_cue_info_session->controller)) return true;

  g_cue_info_session.reset();
  return false;
}

bool shutdown_native_cue_info_command()
{
  if (!g_cue_info_session) return true;
  if (!ui::force_close_cue_info_window()) return false;
  g_cue_info_session.reset();
  return true;
}

} // namespace reaadr::reaper
