#include "dk_session.h"

#include <algorithm>

namespace dk {

void HostSession::stop() {
  stop_ = true;
  if (on_abort) on_abort();
}

SessionStats HostSession::stats() const {
  SessionStats s;
  s.frames = frames_;
  s.bytes = ch_.bytes_sent();
  s.rttMs = rtt_;
  s.quality = quality_;
  return s;
}

void HostSession::run() {
  quality_ = maxQuality_ = set_.quality;
  maxFps_ = set_.maxFps;
  half_ = set_.half;
  enc_.set_jpeg_quality(set_.quality);
  std::thread rd([this] { reader(); });
  streamer();
  stop_ = true;
  if (on_abort) on_abort();  // the reader may be waiting for data
  rd.join();
  in_.release_all();  // nothing stays pressed after the phone is gone
  in_.confine(nullptr);
}

// ---------------------------------------------------------------- input and control
void HostSession::reader() {
  uint8_t type;
  std::vector<uint8_t> p;
  while (!stop_) {
    if (!ch_.recv(&type, &p)) break;
    handle(type, p);
  }
  stop_ = true;
}

void HostSession::handle(uint8_t type, const std::vector<uint8_t>& p) {
  BR r(p.data(), p.size());
  int64_t now = now_ms();
  auto active = [&] {  // the screen is about to change: look often for a while
    activeUntil_ = now + 1500;
    if (on_input) on_input();
  };
  switch (type) {
    case M_ACK: {
      uint32_t id = r.u32();
      if (!r.ok) return;
      int64_t sent = sentAt_[id & 15];
      if (sent > 0) {
        double rtt = double(now - sent);
        rtt_ = rtt_ == 0 ? rtt : rtt_ * 0.8 + rtt * 0.2;
      }
      if (inflight_ > 0) inflight_--;
      if (++acks_ % 8 == 0) {  // keep the delay low: lower the JPEG quality when the network is slow, raise it back when fast
        int q = quality_;
        if (rtt_ > 90 && q > 35) q = std::max(35, q - 6);
        else if (rtt_ < 40 && q < maxQuality_) q = std::min(int(maxQuality_), q + 3);
        quality_ = q;  // applied by the streaming thread before the next picture
      }
      break;
    }
    case M_MOUSE_ABS: {
      int x = r.i32(), y = r.i32();
      if (!r.ok || !input_allowed()) return;
      int px = monX_ + x * scaleA_, py = monY_ + y * scaleA_;
      if (mode_ == MODE_SECOND) {  // never outside the second screen, whatever the phone says
        px = std::clamp(px, int(monX_), monX_ + std::max(1, int(monW_)) - 1);
        py = std::clamp(py, int(monY_), monY_ + std::max(1, int(monH_)) - 1);
      }
      ptrX_ = px;
      ptrY_ = py;
      in_.mouse_abs(px, py);
      active();
      break;
    }
    case M_MOUSE_BTN: {
      int b = r.u8();
      bool down = r.u8() != 0;
      if (!r.ok || !input_allowed()) return;
      if (mode_ == MODE_SECOND && down) in_.mouse_abs(ptrX_, ptrY_);  // the PC's pointer may be elsewhere by now
      in_.mouse_button(b, down);
      active();
      break;
    }
    case M_WHEEL: {
      int dx = int16_t(r.u16()), dy = int16_t(r.u16());
      if (!r.ok || !input_allowed()) return;
      if (mode_ == MODE_SECOND) in_.mouse_abs(ptrX_, ptrY_);
      in_.wheel(dx, dy);
      active();
      break;
    }
    case M_KEY: {
      uint16_t vk = r.u16(), scan = r.u16();
      uint8_t flags = r.u8();
      if (r.ok && input_allowed()) { in_.key(vk, scan, (flags & 1) != 0, (flags & 2) != 0); active(); }
      break;
    }
    case M_TEXT: {
      std::string s = r.str();
      if (!r.ok || !input_allowed()) return;
      std::u16string u;  // UTF-8 -> UTF-16
      for (size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        uint32_t cp;
        int extra = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (extra < 0 || i + size_t(extra) >= s.size() + (extra == 0 ? 1 : 0)) { i++; continue; }
        cp = extra == 0 ? c : (c & (0x3F >> extra));
        for (int k = 1; k <= extra; k++) cp = (cp << 6) | (static_cast<unsigned char>(s[i + size_t(k)]) & 0x3F);
        i += size_t(extra) + 1;
        if (cp >= 0x10000) { cp -= 0x10000; u += char16_t(0xD800 + (cp >> 10)); u += char16_t(0xDC00 + (cp & 0x3FF)); }
        else u += char16_t(cp);
      }
      in_.text(u);
      active();
      break;
    }
    case M_KEYCHAR: { uint32_t ch = r.u32(); uint8_t mods = r.u8(); if (r.ok && input_allowed()) { in_.key_char(ch, mods); active(); } break; }
    case M_RELEASE_ALL: in_.release_all(); break;
    case M_SET_QUALITY: {
      int q = r.u8(), fps = r.u8();
      bool half = r.u8() != 0;
      if (!r.ok) return;
      maxQuality_ = std::clamp(q, 30, 95);
      quality_ = maxQuality_.load();
      maxFps_ = std::clamp(fps, 5, 60);
      if (half != half_) { half_ = half; needInfo_ = true; needFull_ = true; }
      break;
    }
    case M_SELECT_MONITOR: {
      int i = r.u8();
      if (!r.ok) return;
      pendingMonitor_ = i;  // applied by the streaming thread
      break;
    }
    case M_REQUEST_FULL: needFull_ = true; break;
    case M_EXTEND: pendingExtend_ = true; active(); break;
    case M_MODE: {
      int m = r.u8();
      if (r.ok && (m == MODE_MAIN || m == MODE_SECOND || m == MODE_MIRROR)) {
        secondReady_ = false;
        mode_ = m;
      }
      break;
    }
    case M_PHONE_FRAME: {
      uint32_t id = r.u32();
      int w = r.u16(), h = r.u16();
      if (!r.ok || mode_ != MODE_MIRROR || w <= 0 || h <= 0 || r.left() == 0) return;
      if (on_phone_frame) on_phone_frame(p.data() + (p.size() - r.left()), r.left(), w, h);
      BW a;
      a.u32(id);
      ch_.send(M_PHONE_ACK, a.b);
      break;
    }
    case M_PING: { BW w; w.raw(p.data(), p.size()); ch_.send(M_PONG, w.b); break; }
    default: break;
  }
}

// ---------------------------------------------------------------- the screen
bool HostSession::send_screen_info(int streamW, int streamH) {
  BW w;
  int n = src_.monitor_count();
  w.u8(uint8_t(src_.selected()));
  w.u8(uint8_t(n));
  for (int i = 0; i < n; i++) {
    MonitorInfo m = src_.monitor(i);
    w.i32(m.x); w.i32(m.y); w.i32(m.w); w.i32(m.h);
    w.u8(m.primary ? 1 : 0);
  }
  w.u16(uint16_t(streamW));
  w.u16(uint16_t(streamH));
  w.u8(uint8_t(scale_));
  return ch_.send(M_SCREEN_INFO, w.b);
}

static void downscale_half(const uint8_t* src, int w, int h, int stride, std::vector<uint8_t>* out, int* ow, int* oh) {
  *ow = w / 2;
  *oh = h / 2;
  out->resize(size_t(*ow) * size_t(*oh) * 4);
  for (int y = 0; y < *oh; y++) {
    const uint8_t* a = src + size_t(2 * y) * size_t(stride);
    const uint8_t* b = a + stride;
    uint8_t* d = out->data() + size_t(y) * size_t(*ow) * 4;
    for (int x = 0; x < *ow; x++, d += 4) {
      const uint8_t* p0 = a + 8 * x;
      const uint8_t* p1 = b + 8 * x;
      for (int c = 0; c < 4; c++) d[c] = uint8_t((p0[c] + p0[c + 4] + p1[c] + p1[c + 4] + 2) >> 2);
    }
  }
}

void HostSession::streamer() {
  uint32_t frameId = 1;
  int64_t nextCapture = 0, lastCursor = 0, lastChange = now_ms(), oldestWait = 0;
  CursorState lastCur;
  bool haveCur = false;
  std::vector<uint8_t> payload, scaled;
  int lastW = 0, lastH = 0;
  int applied = MODE_UNKNOWN;
  const int64_t started = now_ms();
  int64_t secondSince = 0;
  bool extendAsked = false;
  while (!stop_) {
    int64_t now = now_ms();
    int mode = mode_;
    if (mode == MODE_UNKNOWN) {  // the phone says which mode first; an older app never does
      if (now - started < modeWaitMs) { sleep_ms(5); continue; }
      int expected = MODE_UNKNOWN;
      mode_.compare_exchange_strong(expected, MODE_MAIN);
      continue;
    }
    if (mode != applied) {
      if (applied != MODE_UNKNOWN && mode != MODE_WAITING) in_.release_all();  // switching: nothing stays pressed
      applied = mode;
      in_.confine(nullptr);
      secondReady_ = false;
      secondSince = now;
      extendAsked = false;
      needInfo_ = true;
      needFull_ = true;
      if (mode == MODE_MAIN) {
        std::lock_guard<std::mutex> lk(mu_);
        for (int i = 0, n = src_.monitor_count(); i < n; i++)
          if (src_.monitor(i).primary) { src_.select_monitor(i); break; }
      }
      if (on_mode) on_mode(mode);
    }
    if (mode == MODE_MIRROR || mode == MODE_WAITING) { sleep_ms(10); continue; }
    if (mode == MODE_SECOND) {  // nothing is shown and nothing is done until the phone is on a screen of its own
      MonitorInfo m;
      bool own = false;
      {
        std::lock_guard<std::mutex> lk(mu_);
        m = src_.monitor(src_.selected());
        own = src_.monitor_count() > 1 && !m.primary;
        if (!own && !secondReady_) {
          for (int i = 0, n = src_.monitor_count(); i < n && !own; i++)
            if (!src_.monitor(i).primary && src_.select_monitor(i)) { m = src_.monitor(i); own = true; }
        }
      }
      if (!own) {
        int64_t waited = now - secondSince;
        if (secondReady_ || waited > secondWaitMs) {
          BW w;
          w.u8(secondReady_ ? MF_SECOND_SCREEN_GONE : MF_NO_SECOND_SCREEN);
          if (secondReady_) in_.release_all();
          secondReady_ = false;
          in_.confine(nullptr);
          int expected = MODE_SECOND;
          mode_.compare_exchange_strong(expected, MODE_WAITING);
          if (!ch_.send(M_MODE_FAIL, w.b)) break;
          continue;
        }
        if (!extendAsked) {
          extendAsked = true;
          if (on_extend) on_extend();
          std::lock_guard<std::mutex> lk(mu_);
          src_.extend();
          continue;
        }
        sleep_ms(50);
        continue;
      }
      if (!secondReady_) {
        monX_ = m.x; monY_ = m.y; monW_ = m.w; monH_ = m.h;
        ptrX_ = m.x + m.w / 2;
        ptrY_ = m.y + m.h / 2;
        in_.confine(&m);
        secondReady_ = true;
        needInfo_ = true;
        needFull_ = true;
      }
    }
    // the cursor is sent on its own and very often: it is what the person watches most
    if (now - lastCursor >= 4) {
      lastCursor = now;
      CursorState c = in_.cursor();
      // a pointer that is on another screen is not drawn on the one the phone looks at
      if (c.x < monX_ || c.y < monY_ || c.x >= monX_ + monW_ || c.y >= monY_ + monH_) c.visible = false;
      if (!haveCur || !(c == lastCur)) {
        BW w;
        w.i32((c.x - monX_) / scaleA_);
        w.i32((c.y - monY_) / scaleA_);
        w.u8(c.shape);
        w.u8(c.visible ? 1 : 0);
        if (!ch_.send(M_CURSOR, w.b)) break;
        lastCur = c;
        haveCur = true;
      }
    }
    // flow control: never more than 2 pictures on the way (a queue means delay)
    if (inflight_ >= 2) {
      if (oldestWait == 0) oldestWait = now;
      if (now - oldestWait > 3000) { inflight_ = 0; oldestWait = 0; }  // acknowledgements were lost: carry on
      sleep_ms(1);
      continue;
    }
    oldestWait = 0;
    int interval = 1000 / std::max(1, int(maxFps_));
    if (now >= activeUntil_ && now - lastChange > 1500) interval = 100;  // nothing happens: look 10 times a second
    else if (now >= activeUntil_) interval = std::max(interval, 33);
    if (now < nextCapture) { sleep_ms(1); continue; }
    nextCapture = now + interval;

    Grabbed g;
    bool ok;
    {
      std::lock_guard<std::mutex> lk(mu_);
      if (pendingExtend_.exchange(false)) {
        if (on_extend) on_extend();
        src_.extend();
      }
      // a screen was plugged in, removed or moved: the phone must know
      uint64_t sig = 1469598103934665603ull;
      for (int i = 0, n = src_.monitor_count(); i < n; i++) {
        MonitorInfo m = src_.monitor(i);
        for (int v : {m.x, m.y, m.w, m.h, m.primary ? 1 : 0}) sig = (sig ^ uint64_t(uint32_t(v))) * 1099511628211ull;
      }
      if (sig != layoutSig_) {
        if (layoutSig_ != 0) {
          if (src_.selected() >= src_.monitor_count()) src_.select_monitor(0);
          needInfo_ = true;
          needFull_ = true;
        }
        layoutSig_ = sig;
      }
      int pm = pendingMonitor_.exchange(-1);
      if (pm >= 0 && !(mode == MODE_SECOND && src_.monitor(pm).primary) && src_.select_monitor(pm)) {
        needInfo_ = true;
        needFull_ = true;
        if (mode == MODE_SECOND) secondReady_ = false;  // another second screen: confine to it
      }
      // second-screen mode: if that screen just went away, the main screen is neither shown nor clicked
      if (mode == MODE_SECOND && (src_.monitor_count() < 2 || src_.monitor(src_.selected()).primary)) continue;
      if (needFull_.exchange(false)) enc_.force_full();
      scale_ = half_ ? 2 : 1;
      MonitorInfo mi = src_.monitor(src_.selected());
      monX_ = mi.x;
      monY_ = mi.y;
      monW_ = mi.w;
      monH_ = mi.h;
      uint64_t view = uint64_t(uint32_t(mi.x)) << 32 ^ uint64_t(uint32_t(mi.y)) << 16 ^ uint64_t(uint32_t(mi.w)) << 1 ^ uint64_t(mi.primary ? 1 : 0) ^ 0x8000000000000000ull;
      if (view != viewSig_) {
        viewSig_ = view;
        if (on_view) on_view(mi, !mi.primary);
      }
      enc_.set_jpeg_quality(quality_);
      ok = src_.grab(&g);
    }
    if (!ok || g.w <= 0 || g.h <= 0) { sleep_ms(20); continue; }
    if (g.w > 4096 || g.h > 4096) scale_ = 2;  // phones cannot draw a bigger picture
    scaleA_ = scale_;
    const uint8_t* data = g.data;
    int w = g.w, h = g.h, stride = g.stride;
    if (scale_ == 2 && w >= 2 && h >= 2) { downscale_half(g.data, g.w, g.h, g.stride, &scaled, &w, &h); data = scaled.data(); stride = w * 4; }
    else { scale_ = 1; scaleA_ = 1; }
    if (needInfo_.exchange(false) || w != lastW || h != lastH) {
      lastW = w; lastH = h;
      std::lock_guard<std::mutex> lk(mu_);
      if (!send_screen_info(w, h)) break;
    }
    bool sent;
    EncoderStats st;
    {
      std::lock_guard<std::mutex> lk(mu_);
      sent = enc_.encode(data, w, h, stride, frameId, now_ms(), &payload, &st);
    }
    if (sent) {
      sentAt_[frameId & 15] = now_ms();
      if (!ch_.send(M_FRAME, payload)) break;
      frameId++;
      frames_++;
      inflight_++;
      lastChange = now_ms();
    }
  }
}

}  // namespace dk
