// Second-screen mode: keyboard shortcuts that would also change the main screen are caught. Win and Alt are held back
// until the next key is known: Win+D / Win+M minimise only the second screen, Alt+Tab switches only its windows,
// Win+Tab does nothing; everything else is passed on unchanged.
#pragma once
#include <cstdint>
#include <set>
#include <vector>

namespace dk {

struct KeyStroke {
  uint16_t vk = 0, scan = 0;
  bool up = false, ext = false;
};

enum class GuardAction { Send, MinimizeSecond, NextWindowSecond };
struct GuardOut {
  GuardAction action;
  KeyStroke key;
};

class HotkeyGuard {
 public:
  std::vector<GuardOut> push(const KeyStroke& k) {
    std::vector<GuardOut> out;
    Mod* mine = is_win(k.vk) ? &win_ : is_alt(k.vk) ? &alt_ : nullptr;
    if (mine) {
      if (!k.up) {
        if (mine->state == Idle) { mine->state = Held; mine->down = k; }
        else if (mine->state == Sent) out.push_back({GuardAction::Send, k});  // auto-repeat
      } else {
        if (mine->state == Held) { out.push_back({GuardAction::Send, mine->down}); out.push_back({GuardAction::Send, k}); }  // alone: as usual
        else if (mine->state == Sent) out.push_back({GuardAction::Send, k});
        mine->state = Idle;
      }
      return out;
    }
    if (k.up) {
      if (swallowed_.erase(k.vk)) return out;
      out.push_back({GuardAction::Send, k});
      return out;
    }
    if (win_.state == Held || win_.state == Used) {
      if (k.vk == 'D' || k.vk == 'M') { win_.state = Used; swallowed_.insert(k.vk); out.push_back({GuardAction::MinimizeSecond, k}); return out; }
      if (k.vk == 0x09) { win_.state = Used; swallowed_.insert(k.vk); return out; }  // Win+Tab: the task view covers every screen
    }
    if ((alt_.state == Held || alt_.state == Used) && (k.vk == 0x09 || k.vk == 0x1B)) {  // Alt+Tab, Alt+Esc
      alt_.state = Used;
      swallowed_.insert(k.vk);
      out.push_back({GuardAction::NextWindowSecond, k});
      return out;
    }
    for (Mod* m : {&win_, &alt_})
      if (m->state == Held) { m->state = Sent; out.push_back({GuardAction::Send, m->down}); }
    out.push_back({GuardAction::Send, k});
    return out;
  }
  void reset() { win_.state = alt_.state = Idle; swallowed_.clear(); }

 private:
  enum State { Idle, Held, Sent, Used };
  struct Mod { State state = Idle; KeyStroke down; } win_, alt_;
  std::set<uint16_t> swallowed_;
  static bool is_win(uint16_t vk) { return vk == 0x5B || vk == 0x5C; }
  static bool is_alt(uint16_t vk) { return vk == 0x12 || vk == 0xA4 || vk == 0xA5; }
};

}  // namespace dk
