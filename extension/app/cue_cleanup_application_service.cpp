#include "cue_cleanup_application_service.hpp"
#include "../reaadr_reaper/project_transaction.hpp"
#include "../reaadr_core/cue_cleanup.hpp"
#include "../reaadr_core/overlay_settings.hpp"
#include "../reaadr_core/session_commit.hpp"
namespace reaadr::reaper {
CueCleanupApplicationResult CueCleanupApplicationService::clear_characters(
  const std::vector<std::string>& characters)
{
  CueCleanupApplicationResult result;
  if (!api_.inspect || !api_.apply) { result.error = "The native cue-cleanup application API is incomplete."; return result; }
  const core::SessionLoadResult loaded = sessions_.load();
  if (!loaded) { result.error = core::session_load_error_message(loaded); return result; }
  const core::ProjectRenderState existing = api_.inspect(project_, &result.error);
  if (!result.error.empty()) return result;
  const core::CueCleanupPlanResult planned = core::build_cue_cleanup_plan(loaded.model, existing, characters);
  if (!planned) { result.error = planned.error; return result; }
  if (planned.plan.cue_keys.empty()) return result;
  const auto overlay = core::OverlaySettingsRepository(project_state_).load();
  if (!overlay) { result.error = overlay.error; return result; }

  core::SessionCommitOptions options;
  options.snapshot_label = "clear cues";
  options.utc_timestamp = api_.utc_timestamp;
  options.replacement.last_operation = "clear_character_cues";
  options.replacement.build.preroll_seconds = overlay.settings.preroll_seconds;
  core::SessionCommitResult commit;
  CueCleanupApplyResult applied;
  {
    ProjectTransaction transaction(project_, transaction_api_, "ReaADR: clear cues");
    UiRefreshScope refresh(transaction_api_.prevent_ui_refresh);
    commit = core::commit_session_cues(sessions_, planned.remaining_cues, options);
    if (!commit) {
      transaction.mark_failed();
      result.error = commit.error;
      return result;
    }
    if (!planned.plan.empty()) {
      applied = api_.apply(project_, planned.plan, &result.error);
      if (!applied) result.error = applied.error;
    }
    if (result.error.empty()) {
      core::CharacterCompletionRepository completion(project_state_);
      result.error = completion.mark_completed(planned.completed_character_tokens);
    }
    if (!result.error.empty()) transaction.mark_failed();
  }

  if (!result.error.empty()) {
    const auto restored = sessions_.restore_snapshot(commit.snapshot);
    if (!restored) result.error += " Session rollback also failed: " + restored.error;
    return result;
  }
  result.cues_removed = static_cast<int>(planned.plan.cue_keys.size());
  result.regions_removed = applied.regions_removed;
  result.cue_audio_removed = applied.cue_audio_removed;
  result.tracks_removed = applied.tracks_removed;
  return result;
}
} // namespace reaadr::reaper
