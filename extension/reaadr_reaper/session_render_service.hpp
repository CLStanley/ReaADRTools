#pragma once

#include "reaadr_core/cue_cleanup.hpp"
#include "reaadr_core/cue_wav.hpp"
#include "reaadr_core/event_log.hpp"
#include "reaadr_core/overlay_settings.hpp"
#include "reaadr_core/region_timing_sync.hpp"
#include "reaadr_core/session_commit.hpp"
#include "character_filter_adapter.hpp"
#include "render_artifact_adapter.hpp"

#include <functional>
#include <string>
#include <vector>

class ReaProject;

namespace reaadr::reaper {

struct SessionRenderOptions {
  core::SessionCommitOptions commit;
  core::RenderPlanOptions render;
  core::CueWavOptions cue_wav;
  core::EventPublishOptions event;
  std::string cue_audio_path;
  std::string undo_description = "ReaADR: Commit and render session cues";
  std::string commit_event_type = "SessionSaved";
  bool apply_character_filter = true;
  bool publish_events = true;
  // Optional application-layer hook for derived surfaces such as the video
  // overlay. It runs inside the outer model/render transaction, so a failure
  // rolls back both extstate and all previously applied project artifacts.
  std::function<bool(std::string* error)> refresh_overlay;
};

struct SessionRenderResult {
  core::SessionCommitResult commit;
  core::RenderPlan plan;
  CompleteRenderApplyResult render;
  core::CharacterFilterPlan character_filter_plan;
  CharacterFilterApplyResult character_filter;
  core::CueWavResult cue_wav;
  std::vector<core::EventPublishResult> events;
  // Event history is observational and must never turn an already successful
  // model/project commit into a retryable failure. Publication problems are
  // therefore surfaced separately from the operation error.
  std::string event_warning;
  std::string error;
  bool model_rolled_back = false;

  explicit operator bool() const { return error.empty(); }
};

struct RegionTimingRenderOptions {
  SessionRenderOptions session;
  core::RegionTimingSyncOptions timing;
};

struct RegionTimingRenderResult {
  core::RegionTimingSyncResult timing;
  SessionRenderResult render;
  std::string error;

  explicit operator bool() const { return error.empty(); }
};

// Coordinates the canonical extstate commit and every visible REAPER artifact
// under one project undo block. Model restoration happens only after REAPER's
// rollback completes, matching the ordering used by the established Lua flow.
class SessionRenderService {
public:
  SessionRenderService(core::SessionModelRepository& repository,
                       core::EventLogRepository& event_log,
                       core::CharacterFilterRepository& character_filter,
                       core::OverlaySettingsRepository& overlays,
                       core::ProjectStateStore& project_state,
                       ReaProject* project,
                       TrackRegionApi track_region_api,
                       RulerLaneApi ruler_lane_api,
                       CueAudioApi cue_audio_api,
                       TransactionApi transaction_api)
    : repository_(repository),
      event_log_(event_log),
      character_filter_(character_filter),
      overlays_(overlays),
      completion_(project_state),
      project_(project),
      track_region_api_(track_region_api),
      ruler_lane_api_(ruler_lane_api),
      cue_audio_api_(cue_audio_api),
      transaction_api_(transaction_api)
  {
  }

  SessionRenderResult commit_and_render(const std::vector<core::Fields>& cues,
                                        const SessionRenderOptions& options);

  // Accepts user-moved generated regions as timing edits, then rebuilds every
  // cue-derived model record and visible artifact through the same transaction.
  RegionTimingRenderResult sync_region_timings_and_render(
    const RegionTimingRenderOptions& options);

private:
  core::SessionModelRepository& repository_;
  core::EventLogRepository& event_log_;
  core::CharacterFilterRepository& character_filter_;
  core::OverlaySettingsRepository& overlays_;
  core::CharacterCompletionRepository completion_;
  ReaProject* project_ = nullptr;
  TrackRegionApi track_region_api_;
  RulerLaneApi ruler_lane_api_;
  CueAudioApi cue_audio_api_;
  TransactionApi transaction_api_;
};

} // namespace reaadr::reaper
