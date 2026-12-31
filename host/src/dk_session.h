// The host side of one connection: sends the screen, receives the input.
#pragma once
#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>

#include "dk_codec.h"
#include "dk_platform.h"
#include "dk_proto.h"

namespace dk {

struct SessionSettings {
  int quality = 70;     // JPEG quality (the controller may lower it when the network is slow)
  int maxFps = 60;
  bool half = false;    // send the picture at half the size (slow networks / weak phones)
};

struct SessionStats {
  uint64_t frames = 0, bytes = 0;
  double rttMs = 0;
  int quality = 0;
};

class HostSession {
 public:
  HostSession(SecureChannel& ch, ScreenSource& src, InputSink& in, SessionSettings st) : ch_(ch), src_(src), in_(in), set_(st) {}
  void run();    // blocks until the connection ends
  void stop();
  SessionStats stats() const;
  std::function<void(const std::string&)> on_log;
  // which screen the phone looks at (called on the streaming thread when it changes) and "the person just did something"
  std::function<void(const MonitorInfo&, bool secondary)> on_view;
  std::function<void()> on_input;
  std::function<void(int mode)> on_mode;  // (streaming thread) the mode is in effect now
  std::function<void(const uint8_t* jpeg, size_t n, int w, int h)> on_phone_frame;  // (reader thread) mirror mode
  int modeWaitMs = 1500;     // an older app says nothing about the mode: the main screen
  int secondWaitMs = 12000;  // time for the second screen to appear
  std::function<void()> on_extend;  // the phone wants a second screen (streaming thread): the program may plug one in
  std::function<void()> on_abort;  // closes the connection (wakes the reader); called by stop() and when the session ends

 private:
  void reader();
  void streamer();
  void handle(uint8_t type, const std::vector<uint8_t>& p);
  bool send_screen_info(int streamW, int streamH);
  void log(const std::string& s) { if (on_log) on_log(s); }

  SecureChannel& ch_;
  ScreenSource& src_;
  InputSink& in_;
  SessionSettings set_;
  std::mutex mu_;  // only the streaming thread (and rare commands) use the screen source / encoder: input never waits for it
  FrameEncoder enc_;
  std::atomic<bool> stop_{false};
  std::atomic<int> inflight_{0};
  std::atomic<int64_t> activeUntil_{0};
  std::atomic<bool> needInfo_{true}, needFull_{false};
  int64_t sentAt_[16] = {0};
  std::atomic<double> rtt_{0};
  std::atomic<uint64_t> frames_{0}, acks_{0};
  std::atomic<int> quality_{70}, maxQuality_{70};
  std::atomic<int> maxFps_{60};
  std::atomic<bool> half_{false};
  std::atomic<int> pendingMonitor_{-1};
  std::atomic<int> monX_{0}, monY_{0}, monW_{0}, monH_{0}, scaleA_{1};  // the selected monitor, readable without a lock
  std::atomic<bool> pendingExtend_{false};
  std::atomic<int> mode_{MODE_UNKNOWN};
  std::atomic<bool> secondReady_{false};
  std::atomic<int> ptrX_{0}, ptrY_{0};  // where the phone's pointer is (desktop coordinates)
  bool input_allowed() const { return mode_ == MODE_MAIN || (mode_ == MODE_SECOND && secondReady_); }
  uint64_t layoutSig_ = 0, viewSig_ = 0;
  int scale_ = 1;
  mutable std::mutex statMu_;
};

}  // namespace dk
