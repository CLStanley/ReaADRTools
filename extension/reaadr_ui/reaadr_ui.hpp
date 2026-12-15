#pragma once

#include <string>
#include <functional>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#else
#include <swell/swell.h>
#endif

namespace reaadr::ui {

using MessageBoxFn = int (*)(const char*, const char*, int);

#ifdef __linux__
// REAPER's blocking dialog APIs have no placement parameter. Watch for the
// matching foreground window while the host runs its modal message loop.
class CenterHostDialog {
public:
  explicit CenterHostDialog(const char* title);
  ~CenterHostDialog();
  CenterHostDialog(const CenterHostDialog&) = delete;
  CenterHostDialog& operator=(const CenterHostDialog&) = delete;

private:
  static void tick(HWND, UINT, UINT_PTR timer, DWORD);

  static thread_local CenterHostDialog* active_;
  CenterHostDialog* previous_ = nullptr;
  std::string title_;
  std::string caption_;
  HWND owner_ = nullptr;
  UINT_PTR timer_ = 0;
};
#else
class CenterHostDialog {
public:
  explicit CenterHostDialog(const char*) {}
};
#endif

int centered_host_message(MessageBoxFn show, const char* message, const char* title, int type);

// Optional UI backend. Initialization is deliberately best-effort: a missing
// backend must never make the REAPER extension fail to load.
void initialize(MessageBoxFn message_box);
bool available();
void show_test_window();

// Cross-platform message helper used by native windows that need a parented
// confirmation dialog. Windows performs the UTF-8 conversion locally; SWELL
// accepts the UTF-8 strings directly.
int show_message(HWND parent, const std::string& message,
                 const std::string& title, int type);

// Reads a control using its host-reported byte length, including room for NUL.
// Keeping the reader injected lets tests exercise long UTF-8 text without a GUI.
std::string read_control_text(int length, const std::function<void(char*, int)>& read);

} // namespace reaadr::ui
