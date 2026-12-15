#pragma once

#include "cue_manager_controller.hpp"
#include "cue_manager_lifecycle.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <swell/swell.h>
#endif

namespace reaadr::ui {

bool handle_cue_manager_key(const MSG& message);

bool show_cue_manager(CueManagerController& controller);
bool show_preferences(CueManagerController& controller);
// Close the settings window before the host releases its controller.
bool request_close_preferences();

// Requests a synchronous close for the persistent native Manager window. Both
// Win32 and SWELL presentations participate in CueManagerLifecycle, so callers
// may release the persistent controller/service graph only after ownership has
// cleared.
inline bool request_close_cue_manager()
{
  auto& lifecycle = cue_manager_lifecycle();
  if (!lifecycle.is_open()) return true;

  HWND window = reinterpret_cast<HWND>(lifecycle.window());
  if (!window || !IsWindow(window)) {
    lifecycle.closed(lifecycle.window());
    return true;
  }
#ifdef _WIN32
  SendMessageW(window, WM_CLOSE, 0, 0);
#else
  SendMessage(window, WM_CLOSE, 0, 0);
#endif
  return !lifecycle.is_open();
}

} // namespace reaadr::ui
