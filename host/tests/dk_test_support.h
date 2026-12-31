// Test helpers: a synthetic screen (two monitors) and an input recorder.
#pragma once
#include <atomic>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#include "../src/dk_platform.h"
#include "../src/dk_synth.h"

namespace dk {

inline uint32_t crc32_of(const uint8_t* p, size_t n) {
  static uint32_t table[256];
  static bool ready = false;
  if (!ready) {
    for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1; table[i] = c; }
    ready = true;
  }
  uint32_t c = 0xFFFFFFFFu;
  for (size_t i = 0; i < n; i++) c = table[(c ^ p[i]) & 255] ^ (c >> 8);
  return ~c;
}

// monitor 0: w x h at (0,0); monitor 1: (w/2) x (h/2) at (w, 0)
class SynthSource : public ScreenSource {
 public:
  SynthSource(int w, int h, int screens = 2) : w_(w), h_(h), screens_(screens) {}
  int monitor_count() override { return screens_; }
  bool extend() override { if (can_extend) screens_ = 2; return can_extend; }  // "Extend": the second screen appears
  void set_screens(int n) { screens_ = n; }
  std::atomic<bool> can_extend{true};
  MonitorInfo monitor(int i) override {
    MonitorInfo m;
    m.x = i == 0 ? 0 : w_;
    m.y = 0;
    m.w = i == 0 ? w_ : w_ / 2;
    m.h = i == 0 ? h_ : h_ / 2;
    m.primary = i == 0;
    return m;
  }
  int selected() override { return sel_; }
  bool select_monitor(int i) override { if (i < 0 || i >= screens_) return false; sel_ = i; frame_ = 0; return true; }
  bool grab(Grabbed* g) override {
    MonitorInfo m = monitor(sel_);
    buf_.resize(size_t(m.w) * size_t(m.h) * 4);
    synth_render(m.w, m.h, frame_++, buf_.data());
    g->data = buf_.data(); g->w = m.w; g->h = m.h; g->stride = m.w * 4;
    return true;
  }
  static uint32_t final_crc(int w, int h) {
    std::vector<uint8_t> b(size_t(w) * size_t(h) * 4);
    synth_render(w, h, kStaticFrom, b.data());
    return crc32_of(b.data(), b.size());
  }

 private:
  int w_, h_, sel_ = 0, frame_ = 0;
  std::atomic<int> screens_{2};
  std::vector<uint8_t> buf_;
};

class RecordingSink : public InputSink {
 public:
  void mouse_abs(int x, int y) override { add("abs " + std::to_string(x) + " " + std::to_string(y)); cur_.x = x; cur_.y = y; }
  void mouse_button(int b, bool d) override { add("btn " + std::to_string(b) + " " + (d ? "down" : "up")); }
  void wheel(int dx, int dy) override { add("wheel " + std::to_string(dx) + " " + std::to_string(dy)); }
  void key(uint16_t vk, uint16_t scan, bool up, bool ext) override { add("key " + std::to_string(vk) + " " + std::to_string(scan) + " " + (up ? "up" : "down") + (ext ? " ext" : "")); }
  void text(const std::u16string& s) override {
    std::string o;
    for (char16_t c : s) { char b[8]; std::snprintf(b, sizeof b, "%04x", unsigned(c)); o += b; o += ' '; }
    add("text " + o);
  }
  void key_char(uint32_t ch, uint8_t mods) override { add("keychar " + std::to_string(ch) + " " + std::to_string(mods)); }
  void release_all() override { add("release"); }
  CursorState cursor() override { std::lock_guard<std::mutex> g(mu_); return cur_; }
  void confine(const MonitorInfo* m) override {
    std::lock_guard<std::mutex> g(mu_);
    confined_ = m ? "confine " + std::to_string(m->x) + " " + std::to_string(m->y) + " " + std::to_string(m->w) + " " + std::to_string(m->h) : "confine none";
  }
  std::string confined() { std::lock_guard<std::mutex> g(mu_); return confined_; }
  std::vector<std::string> events() { std::lock_guard<std::mutex> g(mu_); return ev_; }

 private:
  void add(const std::string& s) { std::lock_guard<std::mutex> g(mu_); ev_.push_back(s); }
  std::mutex mu_;
  std::vector<std::string> ev_;
  std::string confined_ = "confine none";
  CursorState cur_;
};

}  // namespace dk
