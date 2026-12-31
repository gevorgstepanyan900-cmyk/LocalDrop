#pragma once
#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

#include "dk_platform.h"

namespace dk {

struct SecondScreen {
  bool present = false;
  int w = 0, h = 0;
};
SecondScreen find_second_screen();    // the first screen that is not the main one
// second-screen mode: the keyboard only ever reaches windows of that screen
bool focus_screen(const MonitorInfo& m, void** lastWindow);  // false: there is nothing on it that could take keys
void minimize_screen(const MonitorInfo& m);                  // "show desktop" for that screen only
void next_window_on_screen(const MonitorInfo& m);            // Alt+Tab within that screen
int windows_on_screen(const MonitorInfo& m);
// is a person moving the mouse at the PC itself? (seen while a phone works on a second screen)
bool pc_mouse_recent(unsigned ms, long* x, long* y);
void bring_windows_to_main_screen();  // nothing stays hidden on a screen nobody can see

class WindowFollower {
 public:
  WindowFollower();
  ~WindowFollower();
  void view(const MonitorInfo& m, bool secondary);  // the screen the phone looks at
  void phone_acted();
  void window_appeared(void* window);  // (called by the system hook, on the follower's own thread)

 private:
  void run();
  struct Pending { void* window; unsigned long due; };
  std::vector<Pending> pending_;
  std::vector<void*> existing_;  // windows that were already there: they belong to the person at the PC and stay
  std::atomic<int> x_{0}, y_{0}, w_{0}, h_{0};
  std::atomic<bool> active_{false}, quit_{false};
  std::atomic<unsigned long> actedAt_{0};
  std::thread thread_;  // last: starts when everything above exists
};

}  // namespace dk
