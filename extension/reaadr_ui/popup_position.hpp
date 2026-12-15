#pragma once

#include <reaper_plugin.h>

namespace reaadr::ui {

#ifndef _WIN32
inline HWND foreground_popup_owner()
{
  // SWELL can return the focused control instead of its dialog.
  HWND owner = GetForegroundWindow();
  while (owner && (GetWindowLong(owner, GWL_STYLE) & WS_CHILD))
    owner = GetParent(owner);
  return owner;
}
#endif

enum class WindowCenter { Owner, Monitor };

// Use the owner's monitor for floating windows. Without an owner, use the
// pointer's monitor since an unmapped dialog may still report its origin as 0,0.
inline void center_popup(HWND popup, HWND owner, WindowCenter location = WindowCenter::Owner)
{
  RECT bounds{};
  if (!GetWindowRect(popup, &bounds)) return;

  RECT anchor{};
  const bool has_owner = owner && GetWindowRect(owner, &anchor) &&
                         anchor.right > anchor.left && anchor.bottom > anchor.top;
  POINT pointer{};
  RECT work{};
#ifdef _WIN32
  const bool has_pointer = !has_owner && GetCursorPos(&pointer);
  const HMONITOR monitor = has_pointer
    ? MonitorFromPoint(pointer, MONITOR_DEFAULTTONEAREST)
    : MonitorFromWindow(has_owner ? owner : popup, MONITOR_DEFAULTTONEAREST);
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  if (!GetMonitorInfo(monitor, &info)) return;
  work = info.rcWork;
#else
  if (!has_owner) GetCursorPos(&pointer);
  const RECT pointer_rect{pointer.x, pointer.y, pointer.x + 1, pointer.y + 1};
  SWELL_GetViewPort(&work, has_owner ? &anchor : &pointer_rect, true);
#endif
  if (work.right <= work.left || work.bottom <= work.top) return;

  if (!has_owner || location == WindowCenter::Monitor) anchor = work;
  const auto center_axis = [](auto start, auto end, auto size, auto work_start, auto work_end) {
    const auto desired = start + (end - start - size) / 2;
    const auto last = work_end - size;
    if (desired < work_start || last < work_start) return work_start;
    return desired > last ? last : desired;
  };
  const auto x = center_axis(anchor.left, anchor.right, bounds.right - bounds.left,
                             work.left, work.right);
  const auto y = center_axis(anchor.top, anchor.bottom, bounds.bottom - bounds.top,
                             work.top, work.bottom);
  SetWindowPos(popup, nullptr, static_cast<int>(x), static_cast<int>(y), 0, 0,
               SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

} // namespace reaadr::ui
