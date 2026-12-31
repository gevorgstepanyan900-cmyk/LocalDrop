#include "mirror_win.h"

#include <algorithm>
#include <mutex>
#include <vector>

#include "phone_image.h"

namespace dk {

struct MirrorWindow::State {
  HWND hwnd = nullptr;
  std::mutex mu;
  std::vector<uint8_t> pixels;
  int w = 0, h = 0;
  int shownW = 0, shownH = 0;  // the picture size the window was last sized for
  bool fullscreen = false;
  RECT windowed{};
  std::function<void()> closed;
};

namespace {
const UINT WM_PICTURE = WM_APP + 1;

// as large as fits on the screen without scaling up, keeping the phone's shape
void size_for(MirrorWindow::State* s, int w, int h) {
  if (s->fullscreen) return;
  MONITORINFO mi{};
  mi.cbSize = sizeof mi;
  GetMonitorInfoW(MonitorFromWindow(s->hwnd, MONITOR_DEFAULTTONEAREST), &mi);
  int maxW = (mi.rcWork.right - mi.rcWork.left) * 9 / 10, maxH = (mi.rcWork.bottom - mi.rcWork.top) * 9 / 10;
  double k = std::min(1.0, std::min(double(maxW) / w, double(maxH) / h));
  RECT r = {0, 0, LONG(w * k), LONG(h * k)};
  AdjustWindowRectEx(&r, DWORD(GetWindowLongPtrW(s->hwnd, GWL_STYLE)), FALSE, DWORD(GetWindowLongPtrW(s->hwnd, GWL_EXSTYLE)));
  int ww = r.right - r.left, wh = r.bottom - r.top;
  RECT now;
  GetWindowRect(s->hwnd, &now);
  int x = std::max<int>(mi.rcWork.left, std::min<int>(now.left, mi.rcWork.right - ww));
  int y = std::max<int>(mi.rcWork.top, std::min<int>(now.top, mi.rcWork.bottom - wh));
  SetWindowPos(s->hwnd, nullptr, x, y, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
}

void paint(MirrorWindow::State* s, HDC dc) {
  RECT rc;
  GetClientRect(s->hwnd, &rc);
  int cw = rc.right, ch = rc.bottom;
  std::lock_guard<std::mutex> g(s->mu);
  HBRUSH black = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  if (s->w <= 0 || s->pixels.empty()) {
    FillRect(dc, &rc, black);
    return;
  }
  double k = std::min(double(cw) / s->w, double(ch) / s->h);
  int dw = std::max(1, int(s->w * k)), dh = std::max(1, int(s->h * k)), dx = (cw - dw) / 2, dy = (ch - dh) / 2;
  RECT left = {0, 0, dx, ch}, right = {dx + dw, 0, cw, ch}, top = {dx, 0, dx + dw, dy}, bottom = {dx, dy + dh, dx + dw, ch};
  for (RECT* r : {&left, &right, &top, &bottom}) FillRect(dc, r, black);
  BITMAPINFO bmi{};
  bmi.bmiHeader.biSize = sizeof bmi.bmiHeader;
  bmi.bmiHeader.biWidth = s->w;
  bmi.bmiHeader.biHeight = -s->h;
  bmi.bmiHeader.biPlanes = 1;
  bmi.bmiHeader.biBitCount = 32;
  bmi.bmiHeader.biCompression = BI_RGB;
  SetStretchBltMode(dc, HALFTONE);
  SetBrushOrgEx(dc, 0, 0, nullptr);
  StretchDIBits(dc, dx, dy, dw, dh, 0, 0, s->w, s->h, s->pixels.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
}

void toggle_fullscreen(MirrorWindow::State* s) {
  LONG_PTR style = GetWindowLongPtrW(s->hwnd, GWL_STYLE);
  if (!s->fullscreen) {
    GetWindowRect(s->hwnd, &s->windowed);
    MONITORINFO mi{};
    mi.cbSize = sizeof mi;
    GetMonitorInfoW(MonitorFromWindow(s->hwnd, MONITOR_DEFAULTTONEAREST), &mi);
    SetWindowLongPtrW(s->hwnd, GWL_STYLE, style & ~LONG_PTR(WS_OVERLAPPEDWINDOW));
    SetWindowPos(s->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left,
                 mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED);
  } else {
    SetWindowLongPtrW(s->hwnd, GWL_STYLE, style | WS_OVERLAPPEDWINDOW);
    SetWindowPos(s->hwnd, nullptr, s->windowed.left, s->windowed.top, s->windowed.right - s->windowed.left, s->windowed.bottom - s->windowed.top,
                 SWP_NOZORDER | SWP_FRAMECHANGED);
  }
  s->fullscreen = !s->fullscreen;
  InvalidateRect(s->hwnd, nullptr, FALSE);
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  auto* s = reinterpret_cast<MirrorWindow::State*>(GetWindowLongPtrW(h, GWLP_USERDATA));
  if (msg == WM_NCCREATE) {
    s = static_cast<MirrorWindow::State*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
    s->hwnd = h;
    SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
  }
  if (!s) return DefWindowProcW(h, msg, wp, lp);
  switch (msg) {
    case WM_PICTURE: {
      int w, ht;
      { std::lock_guard<std::mutex> g(s->mu); w = s->w; ht = s->h; }
      if (w > 0 && (w != s->shownW || ht != s->shownH)) {  // first picture, or the phone was turned
        s->shownW = w;
        s->shownH = ht;
        size_for(s, w, ht);
      }
      InvalidateRect(h, nullptr, FALSE);
      return 0;
    }
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
      PAINTSTRUCT ps;
      HDC dc = BeginPaint(h, &ps);
      paint(s, dc);
      EndPaint(h, &ps);
      return 0;
    }
    case WM_SIZE: InvalidateRect(h, nullptr, FALSE); return 0;
    case WM_LBUTTONDBLCLK: toggle_fullscreen(s); return 0;
    case WM_KEYDOWN: if (wp == VK_ESCAPE && s->fullscreen) toggle_fullscreen(s); return 0;
    case WM_CLOSE:
      ShowWindow(h, SW_HIDE);
      if (s->closed) s->closed();
      return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}
}  // namespace

MirrorWindow::MirrorWindow(HINSTANCE inst, HICON icon, const std::wstring& title, std::function<void()> closedByUser) : s_(new State) {
  s_->closed = std::move(closedByUser);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.style = CS_DBLCLKS;
  wc.lpfnWndProc = proc;
  wc.hInstance = inst;
  wc.hIcon = icon;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = L"LocalDeskPhoneScreen";
  RegisterClassExW(&wc);  // (fails harmlessly when registered already)
  CreateWindowExW(0, wc.lpszClassName, title.c_str(), WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 360, 700, nullptr, nullptr, inst, s_);
  if (s_->hwnd) {
    ShowWindow(s_->hwnd, SW_SHOWNORMAL);
    SetForegroundWindow(s_->hwnd);
  }
}

MirrorWindow::~MirrorWindow() {
  if (s_->hwnd) {
    SetWindowLongPtrW(s_->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(s_->hwnd);
  }
  delete s_;
}

void MirrorWindow::frame(const uint8_t* jpeg, size_t n) {
  std::vector<uint8_t> px;
  int w = 0, h = 0;
  if (!decode_phone_jpeg(jpeg, n, &px, &w, &h)) return;
  {
    std::lock_guard<std::mutex> g(s_->mu);
    s_->pixels.swap(px);
    s_->w = w;
    s_->h = h;
  }
  PostMessageW(s_->hwnd, WM_PICTURE, 0, 0);
}

}  // namespace dk
