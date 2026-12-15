#pragma once
#include "../reaadr_reaper/cue_cleanup_adapter.hpp"
#include "../reaadr_core/model_repository.hpp"
#include <functional>
#include <string>
#include <utility>
#include <vector>
namespace reaadr::reaper {
struct CueCleanupApplicationApi {
  std::function<core::ProjectRenderState(ReaProject*, std::string* error)> inspect;
  std::function<CueCleanupApplyResult(ReaProject*, const core::CueCleanupPlan&, std::string* error)> apply;
  std::string utc_timestamp;
};
struct CueCleanupApplicationResult {
  int cues_removed = 0, regions_removed = 0, cue_audio_removed = 0, tracks_removed = 0;
  std::string error;
  explicit operator bool() const { return error.empty(); }
};
class CueCleanupApplicationService {
public:
  CueCleanupApplicationService(core::SessionModelRepository& sessions,
                               core::ProjectStateStore& project_state,
                               TransactionApi transaction_api,
                               CueCleanupApplicationApi api, ReaProject* project = nullptr)
    : sessions_(sessions), project_state_(project_state), transaction_api_(transaction_api),
      api_(std::move(api)), project_(project) {}
  CueCleanupApplicationResult clear_characters(const std::vector<std::string>& characters);
private:
  core::SessionModelRepository& sessions_;
  core::ProjectStateStore& project_state_;
  TransactionApi transaction_api_;
  CueCleanupApplicationApi api_;
  ReaProject* project_;
};
} // namespace reaadr::reaper