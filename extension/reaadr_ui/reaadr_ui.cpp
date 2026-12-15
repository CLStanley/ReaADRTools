#include "reaadr_ui.hpp"
#ifdef _WIN32
#include "win32_utf8.hpp"
#endif
#include <limits>
#include <stdexcept>

#include "popup_position.hpp"

namespace reaadr::ui {
namespace {
MessageBoxFn g_message_box = nullptr;
}

#ifdef __linux__
thread_local CenterHostDialog* CenterHostDialog::active_ = nullptr;

CenterHostDialog::CenterHostDialog(const char* title)
  : previous_(active_), title_(title), caption_(title_.size() + 2, '\0'),
    owner_(foreground_popup_owner())
{
  active_ = this;
  timer_ = SetTimer(nullptr, 0, 25, tick);
}

CenterHostDialog::~CenterHostDialog()
{
  if (timer_) KillTimer(nullptr, timer_);
  active_ = previous_;
}

void CenterHostDialog::tick(HWND, UINT, UINT_PTR timer, DWORD)
{
  auto* dialog = active_;
  if (!dialog || timer != dialog->timer_) return;

  HWND window = foreground_popup_owner();
  if (!window || window == dialog->owner_ || !IsWindowVisible(window)) return;
  dialog->caption_[0] = '\0';
  GetWindowText(window, dialog->caption_.data(), static_cast<int>(dialog->caption_.size()));
  if (dialog->title_ != dialog->caption_.c_str()) return;

  KillTimer(nullptr, timer);
  dialog->timer_ = 0;
  const HWND owner = IsWindow(dialog->owner_) ? dialog->owner_ : nullptr;
  center_popup(window, owner, WindowCenter::Monitor);
}
#endif

int centered_host_message(MessageBoxFn show, const char* message, const char* title, int type)
{
  const CenterHostDialog placement(title);
  return show(message, title, type);
}

std::string read_control_text(int length, const std::function<void(char*, int)>& read)
{
  if (length < 0 || length == std::numeric_limits<int>::max())
    throw std::length_error("Invalid control text length");
  std::string value(static_cast<std::size_t>(length) + 1, '\0');
  read(value.data(), length + 1);
  value.resize(value.find('\0'));
  return value;
}

void initialize(MessageBoxFn message_box)
{
  g_message_box = message_box;
}

bool available()
{
  return g_message_box != nullptr;
}

int show_message(HWND parent, const std::string& message,
                 const std::string& title, int type)
{
#ifdef _WIN32
  return win32::message_box_utf8(parent, message, title, type);
#else
  const CenterHostDialog placement(title.c_str());
  return MessageBox(parent, message.c_str(), title.c_str(), type);
#endif
}

void show_test_window()
{
  if (!g_message_box) return;
  centered_host_message(g_message_box,
    "Native ReaADR Tools UI backend is active.\n\n"
    "This test window is intentionally isolated from the Lua Manager and Cue Manager.",
    "ReaADR Tools — Native UI Test", 0);
}

} // namespace reaadr::ui
