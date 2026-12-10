// LocalDrop window layout: pure arithmetic (no Windows calls), so it can be tested on any machine at any size / DPI.
#pragma once
#include <algorithm>

namespace ld {

struct Rect {
  int x = 0, y = 0, w = 0, h = 0;
  int right() const { return x + w; }
  int bottom() const { return y + h; }
};

struct UiState {
  int w = 560, h = 700;   // client area in pixels
  int dpi = 96;
  bool hint = true;       // the "How it works" card is wanted
  bool settings = false;  // the settings panel is open
};

struct UiLayout {
  Rect header, hintCard, hintBtn, lblDev, list, btnFiles, btnFolder, status, cancel, progress, toggle;
  Rect nameLbl, name, langLbl, lang, dirLbl, dir, browse, open, autoChk, ip, add, fw, logLbl, log;
  bool hintShown = false;
  int needed = 0;  // client height at which everything fits with the list at its minimum
};

inline int ui_scale(int v, int dpi) { return (v * dpi + 48) / 96; }

// The hint card is hidden while the settings are open (there is no room for both on a small screen).
inline UiLayout compute_layout(const UiState& s) {
  auto S = [&](int v) { return ui_scale(v, s.dpi); };
  const int m = S(16), g = S(10);
  const int listMin = S(100);

  auto build = [&](int listH) {
    UiLayout L;
    L.header = {0, 0, s.w, S(76)};
    int y = L.header.h + S(14);
    L.hintShown = s.hint && !s.settings;
    if (L.hintShown) {
      L.hintCard = {m, y, s.w - 2 * m, S(184)};
      L.hintBtn = {L.hintCard.right() - S(14) - S(110), L.hintCard.bottom() - S(14) - S(32), S(110), S(32)};
      y += L.hintCard.h + g;
    }
    L.lblDev = {m, y, s.w - 2 * m, S(20)};
    y += S(24);
    L.list = {m, y, s.w - 2 * m, listH};
    y += listH + g;
    int bw = (s.w - 2 * m - g) / 2;
    L.btnFiles = {m, y, bw, S(48)};
    L.btnFolder = {m + bw + g, y, s.w - 2 * m - bw - g, S(48)};
    y += S(48) + g;
    L.status = {m, y, s.w - 2 * m - S(104), S(20)};
    L.cancel = {s.w - m - S(96), y - S(4), S(96), S(28)};
    y += S(24);
    L.progress = {m, y, s.w - 2 * m, S(8)};
    y += S(8) + S(12);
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
      L.dirLbl = {m, y, s.w - 2 * m, S(20)};
      y += S(22);
      int bt = S(84);
      L.dir = {m, y, s.w - 2 * m - 2 * bt - 2 * S(6), rowH};
      L.browse = {L.dir.right() + S(6), y, bt, rowH};
      L.open = {L.browse.right() + S(6), y, bt, rowH};
      y += step;
      L.autoChk = {m, y, s.w - 2 * m, S(24)};
      y += S(32);
      L.ip = {m, y, s.w - 2 * m - bt - S(6), rowH};
      L.add = {L.ip.right() + S(6), y, bt, rowH};
      y += step;
      L.fw = {m, y, s.w - 2 * m, rowH};
      y += step;
      L.logLbl = {m, y, s.w - 2 * m, S(20)};
      y += S(22);
      L.log = {m, y, s.w - 2 * m, S(70)};
      y += S(70);
    }
    L.needed = y + m;
    return L;
  };

  UiLayout minimal = build(listMin);
  int extra = std::max(0, s.h - minimal.needed);
  UiLayout L = build(listMin + extra);
  if (s.settings) {  // spare height goes to the log, not to the device list
    L = build(listMin);
    L.log.h += extra;
  }
  L.needed = minimal.needed;
  return L;
}

}  // namespace ld
