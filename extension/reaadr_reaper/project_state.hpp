#pragma once

#include "reaadr_core/model_repository.hpp"
#include "reaadr_core/manager_preferences.hpp"

#include <cstddef>

class ReaProject;
struct reaper_plugin_info_t;

namespace reaadr::reaper {

// Function pointers are supplied after REAPERAPI_LoadAPI succeeds. This makes
// buffer growth and error handling testable without linking the REAPER host.
struct ProjectStateApi {
  int (*get)(ReaProject*, const char*, const char*, char*, int) = nullptr;
  int (*set)(ReaProject*, const char*, const char*, const char*) = nullptr;
};

struct GlobalStateApi {
  const char* (*get)(const char*, const char*) = nullptr;
  void (*set)(const char*, const char*, const char*, bool) = nullptr;
};

class ProjectStateStore final : public core::ProjectStateStore {
public:
  ProjectStateStore(ReaProject* project, ProjectStateApi api) : project_(project), api_(api) {}

  core::StateReadResult read(const char* name_space, const char* key) const override;
  bool write(const char* name_space, const char* key, const std::string& value) override;

private:
  // Start small for ordinary settings, but allow large cue sessions. Reads
  // grow only when the previous buffer appears completely filled.
  static constexpr std::size_t kInitialCapacity = 64U * 1024U;
  static constexpr std::size_t kMaximumCapacity = 64U * 1024U * 1024U;

  ReaProject* project_ = nullptr;
  ProjectStateApi api_;
};

class GlobalStateStore final : public core::GlobalStateStore {
public:
  explicit GlobalStateStore(GlobalStateApi api) : api_(api) {}
  std::string read(const char* name_space, const char* key) const override;
  bool write(const char* name_space, const char* key, const std::string& value) override;

private:
  GlobalStateApi api_;
};

// REAPER project Undo snapshots do not include SetProjExtState data by default.
bool register_project_model_undo(reaper_plugin_info_t* plugin);
void unregister_project_model_undo(reaper_plugin_info_t* plugin);

} // namespace reaadr::reaper
