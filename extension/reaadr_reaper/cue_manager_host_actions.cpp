// Load standard headers before REAPER/WDL declarations: SWELL defines
// min/max macros on non-Windows platforms.
#include <array>
#include <cstring>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "cue_manager_host_actions.hpp"
#include "cue_manager_action_dispatch.hpp"
#include "app/cue_import_request.hpp"
#include "app/cue_import_workflow.hpp"
#include "app/session_export_service.hpp"
#include "cue_manager_session.hpp"
#include "legacy_host.hpp"
#include "native_runtime.hpp"
#include <reaper_plugin.h>
#include "reaper_api.hpp"

namespace reaadr::reaper {
namespace {

std::string export_path(const char* title)
{
  if (!GetUserInputs) return {};

  std::array<char, 4096> path = {};
  if (!GetUserInputs(title, 1, "Output CSV path", path.data(), path.size())) return {};

  std::string output(path.data());
  const auto first = output.find_first_not_of(" \t\r\n");
  const auto last = output.find_last_not_of(" \t\r\n");
  if (first == std::string::npos) return {};

  output = output.substr(first, last - first + 1);
  const auto slash = output.find_last_of("/\\");
  const auto dot = output.find_last_of('.');
  if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
    output += ".csv";
  return output;
}

void export_action(const std::string& action)
{
  const char* title = action == "export_cue_sheet"
    ? "ReaADR: Export Cue Sheet"
    : action == "export_timing_report"
      ? "ReaADR: Export Timing Report"
      : "ReaADR: Export Session Metadata";

  const std::string path = export_path(title);
  if (path.empty()) return;

  const auto loaded = cue_manager_session_host().load_session();
  if (!loaded) {
    ShowMessageBox(core::session_load_error_message(loaded), "ReaADR Export", 0);
    return;
  }

  const auto kind = action == "export_cue_sheet"
    ? SessionExportKind::cue_sheet
    : action == "export_timing_report"
      ? SessionExportKind::timing_report
      : SessionExportKind::session_metadata;
  const auto formatted = format_session_export(loaded.model, kind);
  if (!formatted) {
    ShowMessageBox(formatted.error.c_str(), "ReaADR Export", 0);
    return;
  }

  std::string error;
  if (!write_session_export(path, formatted.content, &error)) {
    ShowMessageBox(error.c_str(), "ReaADR Export", 0);
    return;
  }

  ShowMessageBox(("Exported to:\n" + path).c_str(), "ReaADR Export", 0);
}

void clear_character_cues_action()
{
  if (!GetUserInputs) return;

  std::array<char, 4096> input = {};
  if (!GetUserInputs("ReaADR: Clear Character Cues", 1,
                     "Characters (semicolon-separated):", input.data(), input.size())) {
    return;
  }

  std::vector<std::string> characters;
  std::stringstream values(input.data());
  std::string value;
  while (std::getline(values, value, ';')) {
    const auto first = value.find_first_not_of(" \t\r\n");
    const auto last = value.find_last_not_of(" \t\r\n");
    if (first != std::string::npos)
      characters.push_back(value.substr(first, last - first + 1));
  }

  std::string error;
  const auto result = cue_manager_session_host().clear_characters(characters, error);
  if (!result) {
    if (!error.empty())
      ShowMessageBox(error.c_str(), "ReaADR Clear Character Cues", 0);
    return;
  }

  const std::string summary = "Removed " + std::to_string(result.cues_removed) + " cue(s).";
  ShowMessageBox(summary.c_str(), "ReaADR Clear Character Cues", 0);
}

void run_manager_import_workflow(
  const std::string& serialized_mapping,
  bool preview_only,
  const std::string& mode,
  const std::string& serialized_characters)
{
  CueImportWorkflowRequest request;
  request.serialized_mapping = serialized_mapping;
  request.preview_only = preview_only;
  request.mode = mode;
  request.serialized_characters = serialized_characters;

  if (serialized_mapping.empty()) {
    std::array<char, 4096> saved = {};
    if (GetProjExtState &&
        GetProjExtState(nullptr, "ReaADRTools", "import_mapping_last",
                        saved.data(), saved.size()) > 0) {
      request.persisted_mapping = saved.data();
    }
  }

  CueImportHostUi ui;
  ui.choose_source = [preview_only](std::string& source_path) {
    if (!GetUserInputs) return false;

    std::array<char, 4096> path = {};
    const char* title = preview_only
      ? "ReaADR: Preview Cue Sheet Import"
      : "ReaADR: Import Cue Sheet";
    if (!GetUserInputs(title, 1, "Cue sheet path", path.data(), path.size()))
      return false;

    source_path = path.data();
    return true;
  };
  ui.prompt = [](const std::string& title, const std::string& caption, std::string& value) {
    if (!GetUserInputs) return false;

    std::array<char, 2048> input = {};
    if (!value.empty())
      std::strncpy(input.data(), value.c_str(), input.size() - 1);
    if (!GetUserInputs(title.c_str(), 1, caption.c_str(), input.data(), input.size()))
      return false;

    value = input.data();
    return true;
  };
  ui.message = [](const std::string& title, const std::string& message) {
    if (ShowMessageBox) ShowMessageBox(message.c_str(), title.c_str(), 0);
  };

  CueImportWorkflowCallbacks callbacks;
  callbacks.preview = [](
    const std::string& content,
    const std::string& source_path,
    const std::optional<core::ColumnMapping>& mapping) {
    return cue_manager_session_host().preview_import_content(content, source_path, mapping);
  };
  callbacks.import = [](
    const std::string& content,
    const std::string& source_path,
    const std::optional<core::ColumnMapping>& mapping,
    const std::string& import_mode,
    const std::vector<std::string>& characters) {
    return cue_manager_session_host().import_content(
      content, source_path, mapping, import_mode, characters);
  };

  run_cue_import_workflow(request, ui, callbacks);
}

} // namespace

void run_persistent_native_import_action()
{
  CueImportWorkflowRequest request;
  std::array<char, 4096> saved = {};
  if (GetProjExtState &&
      GetProjExtState(nullptr, "ReaADRTools", "import_mapping_last",
                      saved.data(), saved.size()) > 0) {
    request.persisted_mapping = saved.data();
  }

  CueImportHostUi ui;
  ui.choose_source = [](std::string& source_path) {
    if (!GetUserFileNameForRead) return false;

    std::array<char, 4096> path = {};
    if (!GetUserFileNameForRead(path.data(), "ReaADR: Import Cue Sheet",
                                "csv;tsv;tab;txt;xlsx")) {
      return false;
    }

    source_path = path.data();
    return true;
  };
  ui.prompt = [](const std::string& title, const std::string& caption, std::string& value) {
    if (!GetUserInputs) return false;

    std::array<char, 2048> input = {};
    if (!value.empty())
      std::strncpy(input.data(), value.c_str(), input.size() - 1);
    if (!GetUserInputs(title.c_str(), 1, caption.c_str(), input.data(), input.size()))
      return false;

    value = input.data();
    return true;
  };
  ui.message = [](const std::string& title, const std::string& message) {
    if (ShowMessageBox) ShowMessageBox(message.c_str(), title.c_str(), 0);
  };

  CueImportWorkflowCallbacks callbacks;
  callbacks.preview = [](
    const std::string& content,
    const std::string& source_path,
    const std::optional<core::ColumnMapping>& mapping) {
    return cue_manager_session_host().preview_import_content(content, source_path, mapping);
  };
  callbacks.import = [](
    const std::string& content,
    const std::string& source_path,
    const std::optional<core::ColumnMapping>& mapping,
    const std::string& mode,
    const std::vector<std::string>& characters) {
    return cue_manager_session_host().import_content(
      content, source_path, mapping, mode, characters);
  };

  // Import must share the persistent controller, renderer, and project session
  // used by the modeless Manager. Create that session when Import is invoked first.
  if (!cue_manager_session_host().has_session()) {
    CueManagerSessionConfig config;
    config.project_state_api = {GetProjExtState, SetProjExtState};
    config.global_state_api = {GetExtState, SetExtState};
    config.cleanup_api = legacy_host::cue_cleanup_api();
    config.callbacks.trigger_import =
      [](const std::string& mapping, bool preview, const std::string& mode,
         const std::string& characters) {
        run_manager_import_workflow(mapping, preview, mode, characters);
      };

    std::string error;
    if (!open_native_cue_manager(std::move(config), error)) {
      if (!error.empty()) ShowMessageBox(error.c_str(), "ReaADR Import", 0);
      return;
    }
  }

  run_cue_import_workflow(request, ui, callbacks);
}

void run_persistent_native_cue_manager_action()
{
  CueManagerSessionConfig config;
  config.project_state_api = {GetProjExtState, SetProjExtState};
  config.global_state_api = {GetExtState, SetExtState};
  config.cleanup_api = legacy_host::cue_cleanup_api();
  config.callbacks.trigger_import =
    [](const std::string& mapping, bool preview, const std::string& mode,
       const std::string& characters) {
      run_manager_import_workflow(mapping, preview, mode, characters);
    };
  config.callbacks.trigger_action = [](const std::string& action) {
    const CueManagerActionHost host{
      [](const std::string& name) {
        if (name == "refresh_session") {
          const auto result = cue_manager_session_host().refresh_session([](std::size_t count) {
            const std::string prompt = "Detected " + std::to_string(count) +
              " cue region(s) whose timing differs from the saved session.\n\n"
              "Refresh Session will overwrite those moved regions. Use Update Cues From Regions "
              "first if the moved regions are correct.\n\nContinue with Refresh Session?";
            return ShowMessageBox(prompt.c_str(), "ReaADR Refresh Session", 4) == 6;
          });
          if (result.cancelled) return;
          if (!result) {
            ShowMessageBox(result.error.c_str(), "ReaADR Refresh Session", 0);
            return;
          }
          const auto& render = result.synchronization.render;
          const std::string summary = "Session refreshed.\n\nCue regions updated: " +
            std::to_string(render.tracks_and_regions.regions_updated) +
            "\nCue audio created: " + std::to_string(render.cue_audio.items_created) +
            ", updated: " + std::to_string(render.cue_audio.items_updated);
          ShowMessageBox(summary.c_str(), "ReaADR Refresh Session", 0);
        } else if (name == "sync_regions") {
          const auto result = cue_manager_session_host().sync_regions();
          if (!result) {
            ShowMessageBox(result.error.c_str(), "ReaADR Update Cues From Regions", 0);
            return;
          }
          std::string summary = "Updated " + std::to_string(result.timing.changed_cues) +
            " cue(s) from current region timing.";
          if (result.timing.missing_regions)
            summary += "\n\nCues without a matching generated region kept their saved timing: " +
              std::to_string(result.timing.missing_regions) + ".";
          ShowMessageBox(summary.c_str(), "ReaADR Update Cues From Regions", 0);
        } else if (name == "clear_character_cues") {
          clear_character_cues_action();
        }
      },
      [](const std::string& name) { export_action(name); },
      [](const std::string&, const std::string&) {
        // Preference and overlay-setting actions are handled by the controller
        // before reaching the host callback.
      }
    };
    dispatch_cue_manager_action(action, host);
  };

  std::string error;
  if (!open_native_cue_manager(std::move(config), error) && !error.empty())
    ShowMessageBox(error.c_str(), "ReaADR Cue Manager", 0);
}

} // namespace reaadr::reaper
