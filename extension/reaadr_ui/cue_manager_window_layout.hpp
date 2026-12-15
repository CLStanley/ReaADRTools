#pragma once

#include "cue_manager_window.hpp"
#include "reaadr_reaper/window_docking.hpp"

#include <algorithm>

#include "popup_position.hpp"

namespace reaadr::ui {

// A docker owns the docked rectangle. Keep a separate in-memory floating
// rectangle so closing or undocking never saves the docker's dimensions.
class CueManagerWindowLayout {
public:
  CueManagerWindowLayout(int minimum_width, int minimum_height)
    : minimum_width_(minimum_width), minimum_height_(minimum_height) {}

  void open(HWND hwnd, CueManagerController& controller, HWND owner)
  {
#ifdef _WIN32
    floating_style_ = GetWindowLongPtrW(hwnd, GWL_STYLE);
    floating_owner_ = GetWindow(hwnd, GW_OWNER);
#endif
    floating_ = controller.load_window_layout();
    floating_.has_position = false;
    restore_floating(hwnd);
    center_popup(hwnd, owner, WindowCenter::Monitor);
    capture_floating(hwnd);
  }

  void capture_floating(HWND hwnd)
  {
    if (reaper::inspect_window_dock_state(hwnd).docked()) return;
#ifdef _WIN32
    if (IsIconic(hwnd)) return;
#endif
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect) || rect.right <= rect.left || rect.bottom <= rect.top) return;
    floating_ = {static_cast<int>(rect.right - rect.left), static_cast<int>(rect.bottom - rect.top),
                 -1, static_cast<int>(rect.left), static_cast<int>(rect.top), true};
  }

  void save(HWND hwnd, CueManagerController& controller)
  {
    capture_floating(hwnd);
    auto layout = floating_;
    layout.dock = reaper::inspect_window_dock_state(hwnd).dock_index;
    controller.save_window_layout(layout);
  }

  bool dock(HWND hwnd)
  {
    capture_floating(hwnd);
    if (reaper::dock_window_on_right(hwnd, "ReaADR Tools - Cue Manager", "reaadr.cue_manager"))
      return true;
    show_floating(hwnd);
    return false;
  }

  bool toggle(HWND hwnd)
  {
    if (!reaper::inspect_window_dock_state(hwnd).docked()) return dock(hwnd);
    if (!reaper::remove_window_from_docker(hwnd)) return false;
    show_floating(hwnd);
    return !reaper::inspect_window_dock_state(hwnd).docked();
  }

private:
  void show_floating(HWND hwnd) const
  {
    // DockWindowRemove unregisters the tab. Some host builds leave the
    // client parented to the docker until the extension detaches it.
#ifdef _WIN32
    if (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) SetParent(hwnd, nullptr);
    SetWindowLongPtrW(hwnd, GWL_STYLE, floating_style_);
    SetWindowLongPtrW(hwnd, GWLP_HWNDPARENT,
                      reinterpret_cast<LONG_PTR>(IsWindow(floating_owner_) ? floating_owner_ : nullptr));
    SetWindowTextW(hwnd, L"ReaADR Tools - Cue Manager");
#else
    if (GetParent(hwnd)) SetParent(hwnd, nullptr);
    SetWindowText(hwnd, "ReaADR Tools - Cue Manager");
#endif
    restore_floating(hwnd);
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
  }

  void restore_floating(HWND hwnd) const
  {
    const int width = (std::max)(minimum_width_, floating_.width);
    const int height = (std::max)(minimum_height_, floating_.height);
    const UINT flags = SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED |
      (floating_.has_position ? 0 : SWP_NOMOVE);
    SetWindowPos(hwnd, nullptr, floating_.x, floating_.y, width, height, flags);
  }

  core::WindowLayout floating_;
#ifdef _WIN32
  LONG_PTR floating_style_ = 0;
  HWND floating_owner_ = nullptr;
#endif
  int minimum_width_;
  int minimum_height_;
};

} // namespace reaadr::ui
