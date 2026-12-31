// What the host needs from the operating system: a screen to look at and an input device to press. Windows implements
// them with GDI and SendInput; the tests use a synthetic screen and a recorder.
#pragma once
#include <cstdint>
#include <string>

namespace dk {

struct MonitorInfo {
  int x = 0, y = 0, w = 0, h = 0;  // in the coordinates of the whole desktop
  bool primary = false;
};

struct Grabbed {
  const uint8_t* data = nullptr;  // BGRA, valid until the next grab
  int w = 0, h = 0, stride = 0;
};

class ScreenSource {
 public:
  virtual ~ScreenSource() {}
  virtual int monitor_count() = 0;
  virtual MonitorInfo monitor(int i) = 0;
  virtual int selected() = 0;
  virtual bool select_monitor(int i) = 0;
  virtual bool grab(Grabbed* g) = 0;
  virtual bool extend() { return false; }  // ask the system to use a second screen as its own desktop area ("Extend")
};

struct CursorState {
  int x = 0, y = 0;       // desktop coordinates
  uint8_t shape = 0;      // 0 arrow, 1 text, 2 hand, 3 wait, 4 cross, 5 size N-S, 6 size W-E, 7 size NW-SE, 8 size NE-SW, 9 move, 10 not allowed
  bool visible = true;
  bool operator==(const CursorState& o) const { return x == o.x && y == o.y && shape == o.shape && visible == o.visible; }
};

class InputSink {
 public:
  virtual ~InputSink() {}
  virtual void mouse_abs(int x, int y) = 0;                 // desktop coordinates
  virtual void mouse_button(int button, bool down) = 0;     // 0 left, 1 right, 2 middle, 3 back, 4 forward
  virtual void wheel(int dx, int dy) = 0;                   // in 1/120 notches
  virtual void key(uint16_t vk, uint16_t scan, bool up, bool extended) = 0;
  virtual void text(const std::u16string& s) = 0;           // typed as characters, whatever the keyboard layout
  virtual void key_char(uint32_t ch, uint8_t mods) = 0;     // a key press of the character with Ctrl(1) Alt(2) Shift(4) Win(8)
  virtual void release_all() = 0;                           // lift every pressed key and button
  virtual CursorState cursor() = 0;
  // second-screen mode: nothing the phone does may touch another screen than this one (nullptr: no restriction)
  virtual void confine(const MonitorInfo* screen) { (void)screen; }
};

}  // namespace dk
