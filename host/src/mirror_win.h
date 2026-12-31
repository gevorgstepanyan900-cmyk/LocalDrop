// The window on the PC that shows the phone's screen. Created and destroyed on the program's window thread; pictures
// may come from any thread. Double click: full screen. Closing it ends the connection.
#pragma once
#include <windows.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

namespace dk {

class MirrorWindow {
 public:
  MirrorWindow(HINSTANCE inst, HICON icon, const std::wstring& title, std::function<void()> closedByUser);
  ~MirrorWindow();
  void frame(const uint8_t* jpeg, size_t n);  // any thread
  struct State;

 private:
  State* s_;
};

}  // namespace dk
