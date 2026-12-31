// Screen capture with GDI (works on Windows 7 to 11, no special driver). Compiled on Windows only.
#include <windows.h>

#include <algorithm>
#include <vector>

#include "dk_platform.h"

namespace dk {

class GdiScreenSource : public ScreenSource {
 public:
  GdiScreenSource() { refresh(); }
  ~GdiScreenSource() override { release(); }

  int monitor_count() override { maybe_refresh(); return int(mons_.size()); }
  MonitorInfo monitor(int i) override {
    maybe_refresh();
    if (mons_.empty()) return MonitorInfo();
    return mons_[size_t(std::max(0, std::min(i, int(mons_.size()) - 1)))];
  }
  int selected() override { return sel_; }
  bool select_monitor(int i) override {
    maybe_refresh();
    if (i < 0 || i >= int(mons_.size())) return false;
    sel_ = i;
    return true;
  }

  // the same as Win+P "Extend" (Windows 7+): a second display that only duplicated the first becomes its own screen
  bool extend() override {
    typedef LONG(WINAPI * SetConfig)(UINT32, void*, UINT32, void*, UINT32);
    HMODULE u = GetModuleHandleW(L"user32.dll");
    auto set = u ? reinterpret_cast<SetConfig>(reinterpret_cast<void*>(GetProcAddress(u, "SetDisplayConfig"))) : nullptr;
    if (!set) return false;
    bool ok = set(0, nullptr, 0, nullptr, 0x80 /* SDC_APPLY */ | 0x04 /* SDC_TOPOLOGY_EXTEND */) == 0;
    refresh();
    return ok;
  }

  bool grab(Grabbed* g) override {
    maybe_refresh();
    if (mons_.empty()) return false;
    if (sel_ >= int(mons_.size())) sel_ = 0;
    const MonitorInfo& m = mons_[size_t(sel_)];
    if (!ensure_dib(m.w, m.h)) return false;
    HDC scr = GetDC(nullptr);
    if (scr) {
      // CAPTUREBLT: also layered (transparent) windows, menus and tooltips
      BitBlt(memDC_, 0, 0, m.w, m.h, scr, m.x, m.y, SRCCOPY | CAPTUREBLT);
      ReleaseDC(nullptr, scr);
    }
    // when Windows shows a secure screen (UAC, lock) the copy fails: the last picture stays
    g->data = static_cast<const uint8_t*>(bits_);
    g->w = m.w;
    g->h = m.h;
    g->stride = m.w * 4;
    return true;
  }

 private:
  static BOOL CALLBACK enum_proc(HMONITOR h, HDC, LPRECT, LPARAM lp) {
    auto* self = reinterpret_cast<GdiScreenSource*>(lp);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    if (GetMonitorInfoW(h, &mi)) {
      MonitorInfo m;
      m.x = mi.rcMonitor.left;
      m.y = mi.rcMonitor.top;
      m.w = mi.rcMonitor.right - mi.rcMonitor.left;
      m.h = mi.rcMonitor.bottom - mi.rcMonitor.top;
      m.primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
      self->next_.push_back(m);
    }
    return TRUE;
  }

  void refresh() {
    next_.clear();
    EnumDisplayMonitors(nullptr, nullptr, enum_proc, reinterpret_cast<LPARAM>(this));
    std::stable_sort(next_.begin(), next_.end(), [](const MonitorInfo& a, const MonitorInfo& b) { return a.primary && !b.primary; });
    if (!next_.empty()) mons_ = next_;
    lastRefresh_ = GetTickCount();
  }
  void maybe_refresh() {
    if (GetTickCount() - lastRefresh_ > 2000) refresh();  // a monitor was plugged in / the resolution changed
  }

  bool ensure_dib(int w, int h) {
    if (dib_ && w == dibW_ && h == dibH_) return true;
    release();
    HDC scr = GetDC(nullptr);
    memDC_ = CreateCompatibleDC(scr);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof bmi.bmiHeader;
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;  // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    dib_ = CreateDIBSection(scr, &bmi, DIB_RGB_COLORS, &bits_, nullptr, 0);
    ReleaseDC(nullptr, scr);
    if (!dib_ || !memDC_) { release(); return false; }
    old_ = SelectObject(memDC_, dib_);
    dibW_ = w;
    dibH_ = h;
    return true;
  }
  void release() {
    if (memDC_) {
      if (old_) SelectObject(memDC_, old_);
      DeleteDC(memDC_);
    }
    if (dib_) DeleteObject(dib_);
    memDC_ = nullptr; dib_ = nullptr; old_ = nullptr; bits_ = nullptr; dibW_ = dibH_ = 0;
  }

  std::vector<MonitorInfo> mons_, next_;
  int sel_ = 0;
  DWORD lastRefresh_ = 0;
  HDC memDC_ = nullptr;
  HBITMAP dib_ = nullptr;
  HGDIOBJ old_ = nullptr;
  void* bits_ = nullptr;
  int dibW_ = 0, dibH_ = 0;
};

ScreenSource* make_gdi_source() { return new GdiScreenSource(); }

}  // namespace dk
