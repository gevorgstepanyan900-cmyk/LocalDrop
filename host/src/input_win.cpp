// Mouse and keyboard injection with SendInput (Windows 7 to 11). Compiled on Windows only.
#include <windows.h>

#include <mutex>
#include <set>
#include <vector>

#include "dk_platform.h"
#include "hotkey_guard.h"
#include "second_screen_win.h"

namespace dk {

class WinInputSink : public InputSink {
 public:
  void mouse_abs(int x, int y) override {
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (vw < 2 || vh < 2) return;
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = LONG(((long long)(x - vx) * 65535 + (vw - 1) / 2) / (vw - 1));
    in.mi.dy = LONG(((long long)(y - vy) * 65535 + (vh - 1) / 2) / (vh - 1));
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    SendInput(1, &in, sizeof in);
  }

  void confine(const MonitorInfo* screen) override {
    std::lock_guard<std::mutex> g(mu_);
    confined_ = screen != nullptr;
    if (screen) area_ = *screen;
    guard_.reset();
    lastWindow_ = nullptr;
  }

  void mouse_button(int button, bool down) override {
    INPUT in{};
    in.type = INPUT_MOUSE;
    switch (button) {
      case 0: in.mi.dwFlags = down ? MOUSEEVENTF_LEFTDOWN : MOUSEEVENTF_LEFTUP; break;
      case 1: in.mi.dwFlags = down ? MOUSEEVENTF_RIGHTDOWN : MOUSEEVENTF_RIGHTUP; break;
      case 2: in.mi.dwFlags = down ? MOUSEEVENTF_MIDDLEDOWN : MOUSEEVENTF_MIDDLEUP; break;
      case 3: in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP; in.mi.mouseData = XBUTTON1; break;
      case 4: in.mi.dwFlags = down ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP; in.mi.mouseData = XBUTTON2; break;
      default: return;
    }
    SendInput(1, &in, sizeof in);
    bool park;
    {
      std::lock_guard<std::mutex> g(mu_);
      if (down) buttons_.insert(button); else buttons_.erase(button);
      park = confined_ && !down && buttons_.empty();
    }
    if (park) give_pointer_back();
  }

  void wheel(int dx, int dy) override {
    if (dy) { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_WHEEL; in.mi.mouseData = DWORD(dy); SendInput(1, &in, sizeof in); }
    if (dx) { INPUT in{}; in.type = INPUT_MOUSE; in.mi.dwFlags = MOUSEEVENTF_HWHEEL; in.mi.mouseData = DWORD(dx); SendInput(1, &in, sizeof in); }
    bool confined;
    { std::lock_guard<std::mutex> g(mu_); confined = confined_ && buttons_.empty(); }
    if (confined) give_pointer_back();
  }

  void key(uint16_t vk, uint16_t scan, bool up, bool extended) override {
    std::vector<GuardOut> out;
    MonitorInfo area;
    bool confined;
    {
      std::lock_guard<std::mutex> g(mu_);
      confined = confined_;
      area = area_;
      KeyStroke k;
      k.vk = vk; k.scan = scan; k.up = up; k.ext = extended;
      if (confined) out = guard_.push(k);
      else out.push_back({GuardAction::Send, k});
    }
    for (const GuardOut& o : out) {
      if (o.action == GuardAction::MinimizeSecond) { minimize_screen(area); continue; }
      if (o.action == GuardAction::NextWindowSecond) { next_window_on_screen(area); continue; }
      const KeyStroke& k = o.key;
      bool winKey = k.vk == VK_LWIN || k.vk == VK_RWIN;  // the Start menu opens where the pointer is
      if (confined && !k.up && !winKey && !keyboard_on_second(area)) continue;  // no window there: the key goes nowhere
      send_key(k.vk, k.scan, k.up, k.ext);
      std::lock_guard<std::mutex> g(mu_);
      uint32_t id = uint32_t(k.vk) | (k.ext ? 0x10000u : 0u);
      if (k.up) keys_.erase(id); else keys_.insert(id);
    }
  }

  void text(const std::u16string& s) override {
    if (!keyboard_may_type()) return;
    std::vector<INPUT> v;
    for (char16_t c : s) {
      INPUT in{};
      in.type = INPUT_KEYBOARD;
      in.ki.wScan = WORD(c);
      in.ki.dwFlags = KEYEVENTF_UNICODE;  // any language, whatever the keyboard layout of this PC is
      v.push_back(in);
      in.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
      v.push_back(in);
    }
    if (!v.empty()) SendInput(UINT(v.size()), v.data(), sizeof(INPUT));
  }

  void key_char(uint32_t ch, uint8_t mods) override {
    if (!keyboard_may_type()) return;
    SHORT vks = ch <= 0xFFFF ? VkKeyScanW(WCHAR(ch)) : SHORT(-1);
    // Latin letters and digits are their own virtual key codes: Ctrl+C works with a Russian or Armenian layout too
    if (ch >= 'a' && ch <= 'z') vks = SHORT(ch - 'a' + 'A');
    else if (ch >= 'A' && ch <= 'Z') vks = SHORT(ch | 0x100);  // with Shift
    else if (ch >= '0' && ch <= '9') vks = SHORT(ch);
    if (vks == -1) {  // no key for it on this layout: type it
      std::u16string u;
      if (ch >= 0x10000) { uint32_t c = ch - 0x10000; u += char16_t(0xD800 + (c >> 10)); u += char16_t(0xDC00 + (c & 0x3FF)); }
      else u += char16_t(ch);
      text(u);
      return;
    }
    int state = (vks >> 8) & 7;  // 1 shift, 2 ctrl, 4 alt
    bool ctrl = (mods & 1) || (state & 2), alt = (mods & 2) || (state & 4), shift = (mods & 4) || (state & 1), win = (mods & 8) != 0;
    std::vector<WORD> pressed;
    auto down = [&](WORD vk, bool ext) { if (!is_down(vk, ext)) { send_key(vk, 0, false, ext); pressed.push_back(vk); } };
    if (ctrl) down(VK_CONTROL, false);
    if (alt) down(VK_MENU, false);
    if (shift) down(VK_SHIFT, false);
    if (win) down(VK_LWIN, true);
    send_key(WORD(vks & 0xFF), 0, false, false);
    send_key(WORD(vks & 0xFF), 0, true, false);
    for (auto it = pressed.rbegin(); it != pressed.rend(); ++it) send_key(*it, 0, true, *it == VK_LWIN);
  }

  void release_all() override {
    std::set<uint32_t> keys;
    std::set<int> buttons;
    { std::lock_guard<std::mutex> g(mu_); keys.swap(keys_); buttons.swap(buttons_); }
    for (uint32_t k : keys) send_key(WORD(k & 0xFFFF), 0, true, (k & 0x10000) != 0);
    for (int b : buttons) mouse_button(b, false);
  }

  CursorState cursor() override {
    CursorState s;
    CURSORINFO ci{};
    ci.cbSize = sizeof ci;
    if (GetCursorInfo(&ci)) {
      s.x = ci.ptScreenPos.x;
      s.y = ci.ptScreenPos.y;
      s.visible = (ci.flags & CURSOR_SHOWING) != 0;
      s.shape = shape_of(ci.hCursor);
    }
    return s;
  }

 private:
  bool keyboard_on_second(const MonitorInfo& area) {
    void* last;
    { std::lock_guard<std::mutex> g(mu_); last = lastWindow_; }
    bool ok = focus_screen(area, &last);
    std::lock_guard<std::mutex> g(mu_);
    lastWindow_ = last;
    return ok;
  }
  bool keyboard_may_type() {
    MonitorInfo area;
    { std::lock_guard<std::mutex> g(mu_); if (!confined_) return true; area = area_; }
    return keyboard_on_second(area);
  }
  // someone is using the PC's own mouse: after the phone's click the pointer goes back to where they had it
  static void give_pointer_back() {
    long x = 0, y = 0;
    if (pc_mouse_recent(4000, &x, &y)) {
      Sleep(30);  // the click is handled where it was made first
      SetCursorPos(int(x), int(y));
    }
  }
  static void send_key(WORD vk, WORD scan, bool up, bool ext) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = vk;
    in.ki.wScan = scan ? scan : WORD(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
    in.ki.dwFlags = (up ? KEYEVENTF_KEYUP : 0) | (ext ? KEYEVENTF_EXTENDEDKEY : 0);
    SendInput(1, &in, sizeof in);
  }
  bool is_down(WORD vk, bool ext) {
    std::lock_guard<std::mutex> g(mu_);
    return keys_.count(uint32_t(vk) | (ext ? 0x10000u : 0u)) != 0;
  }
  static uint8_t shape_of(HCURSOR h) {
    static const struct { LPCWSTR id; uint8_t shape; } table[] = {
        {IDC_ARROW, 0}, {IDC_IBEAM, 1}, {IDC_HAND, 2}, {IDC_WAIT, 3}, {IDC_APPSTARTING, 3}, {IDC_CROSS, 4},
        {IDC_SIZENS, 5}, {IDC_SIZEWE, 6}, {IDC_SIZENWSE, 7}, {IDC_SIZENESW, 8}, {IDC_SIZEALL, 9}, {IDC_NO, 10}};
    for (const auto& t : table)
      if (h == LoadCursorW(nullptr, t.id)) return t.shape;
    return 0;
  }
  std::mutex mu_;
  std::set<uint32_t> keys_;
  std::set<int> buttons_;
  bool confined_ = false;
  MonitorInfo area_;
  HotkeyGuard guard_;
  void* lastWindow_ = nullptr;
};

InputSink* make_win_input() { return new WinInputSink(); }

}  // namespace dk
