// "Second screen" help for Windows (compiled on Windows only): while the phone works on another screen than the main one,
// windows that appear because of what was done on the phone are moved there; and windows can be brought back.
#include <windows.h>

#include <atomic>
#include <vector>

#include "second_screen_logic.h"
#include "second_screen_win.h"

namespace dk {

namespace {

// a real application window (not the taskbar, the Start menu, a tooltip or a menu) of another program
bool movable(HWND h) {
  if (!h || !IsWindow(h) || !IsWindowVisible(h) || GetAncestor(h, GA_ROOT) != h) return false;
  LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE), ex = GetWindowLongPtrW(h, GWL_EXSTYLE);
  if ((style & WS_CAPTION) != WS_CAPTION || (ex & WS_EX_TOOLWINDOW)) return false;
  DWORD pid = 0;
  GetWindowThreadProcessId(h, &pid);
  if (pid == GetCurrentProcessId()) return false;
  RECT r;
  return IsIconic(h) || (GetWindowRect(h, &r) && r.right - r.left >= 100 && r.bottom - r.top >= 60);
}

HMONITOR primary_monitor() {
  POINT zero = {0, 0};
  return MonitorFromPoint(zero, MONITOR_DEFAULTTOPRIMARY);
}

// the same relative place on the target screen, not larger than it; a maximized window stays maximized
void move_window(HWND h, HMONITOR target) {
  WINDOWPLACEMENT wp{};
  wp.length = sizeof wp;
  if (!GetWindowPlacement(h, &wp)) return;
  RECT now;
  GetWindowRect(h, &now);
  bool minimized = IsIconic(h) != 0, maximized = IsZoomed(h) != 0;
  RECT normal = (minimized || maximized) ? wp.rcNormalPosition : now;
  HMONITOR from = minimized || maximized ? MonitorFromRect(&normal, MONITOR_DEFAULTTONEAREST) : MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
  if (maximized) from = MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST);
  if (from == target) return;
  MONITORINFO a{}, b{};
  a.cbSize = b.cbSize = sizeof a;
  if (!GetMonitorInfoW(from, &a) || !GetMonitorInfoW(target, &b)) return;
  auto box = [](const RECT& r) { return Box{int(r.left), int(r.top), int(r.right), int(r.bottom)}; };
  Box to = place_on_screen(box(normal), box(a.rcMonitor), box(b.rcWork));
  int x = to.left, y = to.top, w = to.width(), hh = to.height();
  if (minimized) {
    wp.rcNormalPosition = {x, y, x + w, y + hh};
    wp.showCmd = SW_SHOWMINNOACTIVE;
    SetWindowPlacement(h, &wp);
    return;
  }
  if (maximized) ShowWindow(h, SW_RESTORE);
  SetWindowPos(h, nullptr, x, y, w, hh, SWP_NOZORDER | SWP_NOACTIVATE);
  if (maximized) ShowWindow(h, SW_MAXIMIZE);
}

// the mouse at the PC itself (not the phone's injected input)
std::atomic<DWORD> g_pcMoved{0}, g_pcClicked{0};
std::atomic<long> g_pcX{0}, g_pcY{0};

LRESULT CALLBACK mouse_hook(int code, WPARAM wp, LPARAM lp) {
  if (code == HC_ACTION) {
    const auto* m = reinterpret_cast<const MSLLHOOKSTRUCT*>(lp);
    if (!(m->flags & LLMHF_INJECTED)) {
      g_pcMoved = GetTickCount();
      g_pcX = m->pt.x;
      g_pcY = m->pt.y;
      if (wp == WM_LBUTTONDOWN || wp == WM_RBUTTONDOWN || wp == WM_MBUTTONDOWN) g_pcClicked = GetTickCount();
    }
  }
  return CallNextHookEx(nullptr, code, wp, lp);
}

HMONITOR monitor_of(const MonitorInfo& m) {
  POINT c = {m.x + m.w / 2, m.y + m.h / 2};
  return MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST);
}

struct OnScreen { HMONITOR monitor; std::vector<HWND> found; };

BOOL CALLBACK on_screen_proc(HWND h, LPARAM lp) {  // top to bottom
  auto* s = reinterpret_cast<OnScreen*>(lp);
  if (movable(h) && !IsIconic(h) && MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) == s->monitor) s->found.push_back(h);
  return TRUE;
}

std::vector<HWND> windows_of(const MonitorInfo& m) {
  OnScreen s{monitor_of(m), {}};
  EnumWindows(on_screen_proc, reinterpret_cast<LPARAM>(&s));
  return s.found;
}

bool bring_to_front(HWND h) {
  HWND fg = GetForegroundWindow();
  if (fg == h) return true;
  DWORD mine = GetCurrentThreadId(), theirs = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
  bool attached = theirs && theirs != mine && AttachThreadInput(mine, theirs, TRUE);
  SetForegroundWindow(h);
  BringWindowToTop(h);
  if (attached) AttachThreadInput(mine, theirs, FALSE);
  return GetForegroundWindow() == h;
}

BOOL CALLBACK remember_proc(HWND h, LPARAM lp) {
  if (IsWindowVisible(h)) reinterpret_cast<std::vector<void*>*>(lp)->push_back(h);
  return TRUE;
}

thread_local WindowFollower* g_follower = nullptr;

void CALLBACK on_win_event(HWINEVENTHOOK, DWORD, HWND h, LONG object, LONG child, DWORD, DWORD) {
  if (g_follower && object == OBJID_WINDOW && child == CHILDID_SELF) g_follower->window_appeared(h);
}

BOOL CALLBACK bring_back_proc(HWND h, LPARAM) {
  if (movable(h)) move_window(h, primary_monitor());
  return TRUE;
}

BOOL CALLBACK second_proc(HMONITOR m, HDC, LPRECT, LPARAM lp) {
  auto* out = reinterpret_cast<SecondScreen*>(lp);
  MONITORINFO mi{};
  mi.cbSize = sizeof mi;
  if (GetMonitorInfoW(m, &mi) && !(mi.dwFlags & MONITORINFOF_PRIMARY) && !out->present) {
    out->present = true;
    out->w = mi.rcMonitor.right - mi.rcMonitor.left;
    out->h = mi.rcMonitor.bottom - mi.rcMonitor.top;
  }
  return TRUE;
}

}  // namespace

SecondScreen find_second_screen() {
  SecondScreen s;
  EnumDisplayMonitors(nullptr, nullptr, second_proc, reinterpret_cast<LPARAM>(&s));
  return s;
}

void bring_windows_to_main_screen() { EnumWindows(bring_back_proc, 0); }

bool focus_screen(const MonitorInfo& m, void** lastWindow) {
  HMONITOR screen = monitor_of(m);
  HWND fg = GetForegroundWindow();
  if (fg && fg != GetShellWindow() && MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST) == screen) {
    if (lastWindow) *lastWindow = fg;
    return true;
  }
  HWND target = lastWindow ? static_cast<HWND>(*lastWindow) : nullptr;
  if (!target || !movable(target) || IsIconic(target) || MonitorFromWindow(target, MONITOR_DEFAULTTONEAREST) != screen) {
    std::vector<HWND> w = windows_of(m);
    target = w.empty() ? nullptr : w.front();
  }
  if (!target || !bring_to_front(target)) return false;
  if (lastWindow) *lastWindow = target;
  return true;
}

void minimize_screen(const MonitorInfo& m) {
  for (HWND h : windows_of(m)) ShowWindowAsync(h, SW_MINIMIZE);
}

void next_window_on_screen(const MonitorInfo& m) {
  std::vector<HWND> w = windows_of(m);
  if (w.empty()) return;
  bring_to_front(w.size() > 1 ? w.back() : w.front());  // the one that was used longest ago: pressing again goes on
}

int windows_on_screen(const MonitorInfo& m) { return int(windows_of(m).size()); }

bool pc_mouse_recent(unsigned ms, long* x, long* y) {
  DWORD at = g_pcMoved;
  if (!at || GetTickCount() - at > ms) return false;
  if (x) *x = g_pcX;
  if (y) *y = g_pcY;
  return true;
}

WindowFollower::WindowFollower() : thread_([this] { run(); }) {}

WindowFollower::~WindowFollower() {
  quit_ = true;
  thread_.join();
}

void WindowFollower::view(const MonitorInfo& m, bool secondary) {
  x_ = m.x; y_ = m.y; w_ = m.w; h_ = m.h;
  active_ = secondary;
}

void WindowFollower::phone_acted() { actedAt_ = GetTickCount(); }

// Only what the phone caused: it acted a moment ago AND the pointer is on its screen (the person at the PC is left alone).
void WindowFollower::window_appeared(void* window) {
  if (!active_ || GetTickCount() - actedAt_ > 5000) return;
  if (g_pcClicked && static_cast<long>(g_pcClicked - actedAt_) > 0) return;  // the person at the PC opened it
  for (void* w : existing_)
    if (w == window) return;  // it was there before: not ours to move
  pending_.push_back({window, GetTickCount() + 150});
}

void WindowFollower::run() {
  g_follower = this;
  HWINEVENTHOOK shown = SetWinEventHook(EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW, nullptr, on_win_event, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  HWINEVENTHOOK front = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, on_win_event, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
  HHOOK mouse = nullptr;
  bool wasActive = false;
  while (!quit_) {
    bool active = active_;
    if (active && !wasActive) {  // the phone moved to another screen: note what is open and watch the PC's mouse
      existing_.clear();
      EnumWindows(remember_proc, reinterpret_cast<LPARAM>(&existing_));
      mouse = SetWindowsHookExW(WH_MOUSE_LL, mouse_hook, GetModuleHandleW(nullptr), 0);
    } else if (!active && wasActive) {
      if (mouse) UnhookWindowsHookEx(mouse);
      mouse = nullptr;
      g_pcMoved = 0;
      g_pcClicked = 0;
    }
    wasActive = active;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, active ? 15 : 50, QS_ALLINPUT);
    MSG m;
    while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
    for (size_t i = 0; i < pending_.size();) {
      if (int(GetTickCount() - pending_[i].due) < 0) { i++; continue; }
      HWND h = static_cast<HWND>(pending_[i].window);
      pending_.erase(pending_.begin() + long(i));
      if (!active_ || !movable(h) || IsIconic(h)) continue;
      POINT c = {x_ + w_ / 2, y_ + h_ / 2};
      HMONITOR target = MonitorFromPoint(c, MONITOR_DEFAULTTONEAREST);
      if (MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST) != target) move_window(h, target);
    }
  }
  if (mouse) UnhookWindowsHookEx(mouse);
  if (shown) UnhookWinEvent(shown);
  if (front) UnhookWinEvent(front);
  g_follower = nullptr;
}

}  // namespace dk
