#include "project_state.hpp"

#include "reaadr_core/cue_cleanup.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <string_view>
#include <limits>
#include <vector>

#include <reaper_plugin.h>

namespace reaadr::reaper {

core::StateReadResult ProjectStateStore::read(const char* name_space, const char* key) const
{
  if (!api_.get) return {{}, core::StateReadError::unavailable};

  std::size_t capacity = kInitialCapacity;
  while (capacity <= kMaximumCapacity && capacity <= static_cast<std::size_t>((std::numeric_limits<int>::max)())) {
    // Zero initialization guarantees a terminator even if an older REAPER
    // build does not write one when returning an empty value.
    std::vector<char> buffer(capacity, '\0');
    const int result = api_.get(project_, name_space, key, buffer.data(), static_cast<int>(buffer.size()));
    if (result <= 0) return {{}, core::StateReadError::not_found};

    const auto terminator = std::find(buffer.begin(), buffer.end(), '\0');
    const std::size_t length = static_cast<std::size_t>(terminator - buffer.begin());
    if (terminator != buffer.end() && length + 1 < capacity) {
      return {std::string(buffer.data(), length), core::StateReadError::none};
    }

    // A full buffer may mean the value was truncated. Retrying also handles
    // the rare legitimate case where its length exactly matches the boundary.
    if (capacity == kMaximumCapacity) break;
    capacity = (std::min)(capacity * 2U, kMaximumCapacity);
  }
  return {{}, core::StateReadError::value_too_large};
}

bool ProjectStateStore::write(const char* name_space, const char* key, const std::string& value)
{
  if (!api_.set) return false;
  // SetProjExtState returns the namespace's resulting size. Zero is a valid
  // result when deleting an empty/last value, so only negative values fail.
  return api_.set(project_, name_space, key, value.c_str()) >= 0;
}

std::string GlobalStateStore::read(const char* name_space, const char* key) const
{
  if (!api_.get) return {};
  const char* value = api_.get(name_space, key);
  return value ? std::string(value) : std::string();
}

bool GlobalStateStore::write(const char* name_space, const char* key, const std::string& value)
{
  if (!api_.set) return false;
  api_.set(name_space, key, value.c_str(), true);
  return true;
}

namespace {

using Repository = core::SessionModelRepository;
using UndoValues = std::map<std::string, std::string>;
constexpr const char* kUndoHeader = "<REAADR_MODEL_UNDO_V1";

ProjectStateApi g_undo_state_api;
ReaProject* (*g_project_in_load_save)() = nullptr;
bool (*g_enum_project_state)(ReaProject*, const char*, int, char*, int, char*, int) = nullptr;
bool g_project_undo_registered = false;

bool completion_flag(std::string_view key)
{
  return key.find(core::CharacterCompletionRepository::kKeyPrefix) == 0;
}

bool collect_undo_values(ReaProject* project, UndoValues& values)
{
  ProjectStateStore state(project, g_undo_state_api);
  for (const char* key : {Repository::kModelKey, Repository::kSessionIdKey}) {
    const auto stored = state.read(Repository::kNamespace, key);
    if (stored) values.emplace(key, stored.value);
    else if (stored.error != core::StateReadError::not_found) return false;
  }
  std::array<char, 4096> key{};
  for (int index = 0; g_enum_project_state(project, Repository::kNamespace, index,
         key.data(), static_cast<int>(key.size()), nullptr, 0); ++index) {
    // REAPER enumerates project extstate keys in uppercase.
    std::string normalized(key.data());
    for (char& byte : normalized) {
      if (byte >= 'A' && byte <= 'Z') byte = static_cast<char>(byte - 'A' + 'a');
    }
    if (!completion_flag(normalized)) continue;
    const auto stored = state.read(Repository::kNamespace, normalized.c_str());
    if (!stored) return false;
    values.emplace(std::move(normalized), stored.value);
  }
  return true;
}

std::string encode_undo_bytes(std::string_view input)
{
  constexpr char digits[] = "0123456789abcdef";
  std::string result;
  result.reserve(input.size() * 2);
  for (unsigned char byte : input) {
    result.push_back(digits[byte >> 4]);
    result.push_back(digits[byte & 15]);
  }
  return result;
}

bool append_undo_bytes(std::string_view input, std::string& output)
{
  const auto nibble = [](char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    return -1;
  };
  if (input.size() % 2 != 0) return false;
  for (std::size_t index = 0; index < input.size(); index += 2) {
    const int high = nibble(input[index]);
    const int low = nibble(input[index + 1]);
    if (high < 0 || low < 0) return false;
    output.push_back(static_cast<char>(high * 16 + low));
  }
  return true;
}

void save_model_undo(ProjectStateContext* context, bool is_undo, project_config_extension_t*)
{
  if (!is_undo) return;
  ReaProject* project = g_project_in_load_save();
  UndoValues values;
  if (!project || !collect_undo_values(project, values)) return;
  context->AddLine("%s", kUndoHeader);
  for (const auto& [key, value] : values) {
    context->AddLine("K %s", key.c_str());
    // Keep lines short while preserving the exact multiline extstate blob.
    const std::string_view bytes(value);
    constexpr std::size_t chunk_size = 512;
    for (std::size_t offset = 0; offset < bytes.size(); offset += chunk_size)
      context->AddLine("V %s", encode_undo_bytes(bytes.substr(offset, chunk_size)).c_str());
  }
  context->AddLine(">");
}

bool load_model_undo(const char* line, ProjectStateContext* context, bool is_undo,
                     project_config_extension_t*)
{
  if (!is_undo || std::string_view(line) != kUndoHeader) return false;
  UndoValues restored;
  std::string* value = nullptr;
  bool valid = true;
  std::array<char, 4096> buffer{};
  while (context->GetLine(buffer.data(), static_cast<int>(buffer.size())) == 0) {
    std::string_view record(buffer.data());
    const auto first = record.find_first_not_of(" \t");
    if (first != std::string_view::npos) record.remove_prefix(first);
    if (record == ">") {
      ReaProject* project = g_project_in_load_save();
      UndoValues current;
      if (!valid || !project || !collect_undo_values(project, current) || current == restored) return true;
      ProjectStateStore state(project, g_undo_state_api);
      for (const auto& [key, stored] : current) {
        if (restored.count(key) == 0) state.write(Repository::kNamespace, key.c_str(), "");
      }
      for (const auto& [key, stored] : restored)
        state.write(Repository::kNamespace, key.c_str(), stored);
      // Open editors treat revisions as monotonic, including across Undo and Redo.
      Repository(state).bump_revision();
      return true;
    }
    if (record.substr(0, 2) == "K ") {
      record.remove_prefix(2);
      if (record == Repository::kModelKey || record == Repository::kSessionIdKey || completion_flag(record))
        value = &restored[std::string(record)];
      else
        valid = false;
    } else if (record.substr(0, 2) != "V " || !value || !append_undo_bytes(record.substr(2), *value)) {
      valid = false;
    }
  }
  return true;
}

project_config_extension_t g_project_undo_config{load_model_undo, save_model_undo, nullptr, nullptr};

} // namespace

bool register_project_model_undo(reaper_plugin_info_t* plugin)
{
  g_undo_state_api.get = reinterpret_cast<decltype(g_undo_state_api.get)>(plugin->GetFunc("GetProjExtState"));
  g_undo_state_api.set = reinterpret_cast<decltype(g_undo_state_api.set)>(plugin->GetFunc("SetProjExtState"));
  g_project_in_load_save = reinterpret_cast<decltype(g_project_in_load_save)>(plugin->GetFunc("GetCurrentProjectInLoadSave"));
  g_enum_project_state = reinterpret_cast<decltype(g_enum_project_state)>(plugin->GetFunc("EnumProjExtState"));
  if (!g_undo_state_api.get || !g_undo_state_api.set || !g_project_in_load_save || !g_enum_project_state)
    return false;
  g_project_undo_registered = plugin->Register("projectconfig", &g_project_undo_config) != 0;
  return g_project_undo_registered;
}

void unregister_project_model_undo(reaper_plugin_info_t* plugin)
{
  if (plugin && g_project_undo_registered)
    plugin->Register("-projectconfig", &g_project_undo_config);
  g_project_undo_registered = false;
}

} // namespace reaadr::reaper
