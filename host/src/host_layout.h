// Window layout of LocalDesk Host: pure arithmetic (testable on any machine, any size and DPI).
#pragma once
#include <algorithm>

namespace dk {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
};

struct HostUi {
  int w = 520, h = 600, dpi = 96;
  bool connected = false;
  bool hint = true;
  bool settings = false;
  int phones = 0;  // phones seen on the network (at most 3 are listed)
};

struct HostLayout {
  Rect header, status, pinBtn, disconnectBtn, hintCard, hintBtn, toggle;
  Rect phonesCard, phoneRow[3], callBtn[3], event, secondCard, secondBtn;
  bool secondShown = false;
  bool phonesShown = false;
  int rows = 0;
  Rect nameLbl, name, langLbl, lang, autoChk, remLbl, forgetBtn, adminBtn, fwBtn, note, logLbl, log;
  bool hintShown = false;
  int needed = 0;
};

inline int hscale(int v, int dpi) { return (v * dpi + 48) / 96; }

inline HostLayout compute_host_layout(const HostUi& s) {
  auto S = [&](int v) { return hscale(v, s.dpi); };
  const int m = S(16), g = S(12);
  auto build = [&](int extraLog) {
    HostLayout L;
    L.header = {0, 0, s.w, S(76)};
    int y = L.header.h + S(14);
    L.status = {m, y, s.w - 2 * m, s.connected ? S(120) : S(172)};
    if (s.connected) L.disconnectBtn = {L.status.right() - S(16) - S(140), L.status.y + S(16), S(140), S(36)};
    else L.pinBtn = {L.status.right() - S(16) - S(120), L.status.bottom() - S(16) - S(36), S(120), S(36)};
    y += L.status.h + g;
    L.phonesShown = !s.connected && !s.settings;
    if (L.phonesShown) {
      L.rows = std::max(0, std::min(3, s.phones));
      int body = L.rows > 0 ? L.rows * S(44) : S(40);
      L.phonesCard = {m, y, s.w - 2 * m, S(36) + body + S(6)};
      for (int i = 0; i < L.rows; i++) {
        L.phoneRow[i] = {m + S(16), y + S(36) + i * S(44), s.w - 2 * m - S(32), S(40)};
        L.callBtn[i] = {L.phoneRow[i].right() - S(110), L.phoneRow[i].y + S(3), S(110), S(34)};
      }
      y += L.phonesCard.h + S(6);
    }
    // the second-screen card takes the place of the "how to connect" card once that one is gone
    L.secondShown = !s.connected && !s.settings && !(s.hint && s.phones == 0);
    if (L.secondShown) {
      L.secondCard = {m, y, s.w - 2 * m, S(130)};  // title, explanation, then a wide button (long words in some languages)
      L.secondBtn = {L.secondCard.x + S(14), L.secondCard.y + S(84), L.secondCard.w - S(28), S(34)};
      y += L.secondCard.h + S(6);
    }
    L.event = {m + S(4), y, s.w - 2 * m - S(8), S(20)};
    y += S(20) + S(6);
    L.hintShown = s.hint && !s.settings && (s.connected || s.phones == 0);
    if (L.hintShown) {
      L.hintCard = {m, y, s.w - 2 * m, S(176)};
      L.hintBtn = {L.hintCard.right() - S(14) - S(110), L.hintCard.bottom() - S(14) - S(32), S(110), S(32)};
      y += L.hintCard.h + g;
    }
    L.toggle = {m, y, S(220), S(30)};
    y += S(30);
    if (s.settings) {
      const int rowH = S(30), step = S(38), labelW = S(130);
      y += S(8);
      L.nameLbl = {m, y, labelW, rowH};
      L.name = {m + labelW + S(4), y, s.w - 2 * m - labelW - S(4), rowH};
      y += step;
      L.langLbl = {m, y, labelW, rowH};
      L.lang = {m + labelW + S(4), y, s.w - 2 * m - labelW - S(4), rowH};
      y += step;
      L.autoChk = {m, y, s.w - 2 * m, S(24)};
      y += S(32);
      L.remLbl = {m, y, s.w - 2 * m - S(130), rowH};
      L.forgetBtn = {s.w - m - S(120), y, S(120), rowH};
      y += step;
      L.adminBtn = {m, y, s.w - 2 * m, rowH};
      y += step;
      L.fwBtn = {m, y, s.w - 2 * m, rowH};
      y += step;
      L.note = {m, y, s.w - 2 * m, S(58)};
      y += S(62);
      L.logLbl = {m, y, s.w - 2 * m, S(20)};
      y += S(22);
      L.log = {m, y, s.w - 2 * m, S(70) + extraLog};
      y += S(70) + extraLog;
    }
    L.needed = y + m;
    return L;
  };
  HostLayout minimal = build(0);
  int extra = std::max(0, s.h - minimal.needed);
  HostLayout L = s.settings ? build(extra) : minimal;
  L.needed = minimal.needed;
  return L;
}

}  // namespace dk
