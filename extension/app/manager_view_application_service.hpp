#pragma once

#include "reaadr_ui/manager_view_model.hpp"
#include "reaadr_core/model_repository.hpp"
#include "reaadr_core/manager_preferences.hpp"
#include "reaadr_ui/manager_navigation.hpp"
#include "reaadr_reaper/marker_snapshot_adapter.hpp"

#include <functional>
#include <utility>

namespace reaadr::reaper {

struct ManagerViewLoadResult {
  core::ManagerViewModel view;
#ifdef REAADR_LEGACY_MANAGER_TEST_COMPAT
  core::ManagerWindowLayout layout;
#endif
  std::string error;
  explicit operator bool() const { return error.empty() && static_cast<bool>(view); }
};

class ManagerViewApplicationService {
public:
  ManagerViewApplicationService(core::ProjectStateStore& project_state,
                                core::GlobalStateStore* global_state = nullptr,
                                std::function<MarkerSnapshotResult()> preview = {})
    : project_state_(project_state), global_state_(global_state),
      preview_(std::move(preview)) {}

  bool preview_changed() const;

  ManagerViewLoadResult load(const core::CueManagerViewOptions& options,
                             const std::string& requested_tab = {}) const;

private:
  core::ProjectStateStore& project_state_;
  core::GlobalStateStore* global_state_ = nullptr;
  std::function<MarkerSnapshotResult()> preview_;
  mutable std::vector<core::ProjectMarkerCueSource> preview_sources_;
};

} // namespace reaadr::reaper
