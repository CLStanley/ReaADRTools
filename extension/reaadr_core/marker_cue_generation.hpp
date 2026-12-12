#pragma once

#include "session_model.hpp"

#include <string>
#include <vector>

namespace reaadr::core {

struct ProjectMarkerCueSource {
  int marker_id = -1;
  bool is_region = false;
  double start_time = 0.0;
  double end_time = 0.0;
  std::string name;

  bool operator==(const ProjectMarkerCueSource& other) const
  {
    return marker_id == other.marker_id && is_region == other.is_region &&
      start_time == other.start_time && end_time == other.end_time && name == other.name;
  }
};

struct MarkerCueGenerationOptions {
  bool include_markers = true;
  bool include_regions = true;
  bool flexible_export = false;
  double default_duration = 2.0;
  std::string character = "ADR";
};

// Converts a read-only snapshot of REAPER markers/regions into the same cue
// field shape consumed by the canonical session builder. Host enumeration and
// confirmation UI stay outside the domain core.
std::vector<Fields> build_cues_from_project_markers(
  const std::vector<ProjectMarkerCueSource>& sources,
  MarkerCueGenerationOptions options = {});

enum class CueManagerSource { session, regions, markers, empty };

struct LegacyCuePreview {
  CueManagerSource source = CueManagerSource::empty;
  std::vector<Fields> cues;
};

// The legacy Manager browses regions first and uses markers only when there
// are no regions. The returned cues are a read-only projection.
LegacyCuePreview build_legacy_cue_preview(const std::vector<ProjectMarkerCueSource>& sources);

} // namespace reaadr::core
