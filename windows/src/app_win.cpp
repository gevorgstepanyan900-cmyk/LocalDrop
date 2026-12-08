// LocalDrop for Windows 7 - 11: a small native Win32 program (no frameworks, no runtime to install).
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <knownfolders.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <memory>
#include <mutex>
#include <set>
#include <thread>

#include "ld_fs.h"
#include "ld_net.h"
#include "ld_settings.h"

using namespace ld;

// ================================================================== texts (English / Armenian by the Windows language)
struct Str {
  const wchar_t *devices, *sendFiles, *sendFolder, *ipHint, *add, *cancel, *devName, *saveTo, *browse, *open, *autoAccept,
      *ready, *pickDevice, *busy, *sending, *receiving, *ask, *trustAsk, *sentOk, *receivedOk, *declined, *failed, *cancelled,
      *nothing, *noConnect, *listenFail, *menuOpen, *menuExit, *askTitle, *items, *badIp, *noPeers, *dropHere, *folderPick, *skipped,
      *fwButton, *fwLog, *connFrom, *fwAsk, *pullFrom;
};
static const Str EN = {L"Devices on this Wi-Fi network", L"Send files...", L"Send folder...", L"IP address (if a device is not listed)",
                       L"Add", L"Cancel", L"Device name", L"Save received files to", L"Browse...", L"Open",
                       L"Accept automatically from trusted devices", L"Ready. Drop files here or press \"Send\".",
                       L"Select a device in the list first.", L"Another transfer is running.", L"Sending to %ls: %ls  %d%%  %ls/s",
                       L"Receiving from %ls: %ls  %d%%  %ls/s", L"%ls (%ls) wants to send you %d item(s), %ls.\n\nAccept?",
                       L"Always accept from this device without asking?", L"Sent to %ls: %d file(s), %ls",
                       L"Received from %ls: %d file(s), %ls", L"%ls declined the transfer", L"Failed (%ls)", L"Cancelled",
                       L"Nothing to send", L"Cannot connect to %ls", L"Cannot receive: the network port is in use",
                       L"Open", L"Exit", L"Incoming files", L"item(s)", L"Wrong IP address", L"No devices found yet. Open LocalDrop on the other device (same Wi-Fi).",
                       L"Drop files or folders here", L"Choose the folder for received files", L"%d item(s) were skipped",
                       L"Allow in Firewall...", L"Firewall: Windows asks for administrator permission - press Yes in its window.", L"Connection from %ls", L"To receive files from your phone, Windows must allow LocalDrop through the firewall (for all networks).\n\nAllow it now? Windows will ask for administrator permission.",
                       L"The phone cannot connect to this PC directly: connecting to %ls instead"};
static const Str HY = {L"\u054D\u0561\u0580\u0584\u0565\u0580\u0568 \u0561\u0575\u057D Wi-Fi \u0581\u0561\u0576\u0581\u0578\u0582\u0574",
                       L"\u0548\u0582\u0572\u0561\u0580\u056F\u0565\u056C \u0586\u0561\u0575\u056C\u0565\u0580...",
                       L"\u0548\u0582\u0572\u0561\u0580\u056F\u0565\u056C \u0569\u0572\u0569\u0561\u057A\u0561\u0576\u0561\u056F...",
                       L"IP \u0570\u0561\u057D\u0581\u0565 (\u0565\u0569\u0565 \u057D\u0561\u0580\u0584\u0568 \u0579\u056F\u0561 \u0581\u0561\u0576\u056F\u0578\u0582\u0574)",
                       L"\u0531\u057E\u0565\u056C\u0561\u0581\u0576\u0565\u056C", L"\u0549\u0565\u0572\u0561\u0580\u056F\u0565\u056C",
                       L"\u054D\u0561\u0580\u0584\u056B \u0561\u0576\u0578\u0582\u0576\u0568",
                       L"\u0538\u0576\u0564\u0578\u0582\u0576\u057E\u0561\u056E \u0586\u0561\u0575\u056C\u0565\u0580\u0568 \u057A\u0561\u0570\u0565\u056C \u0561\u0575\u057D\u057F\u0565\u0572",
                       L"\u0538\u0576\u057F\u0580\u0565\u056C...", L"\u0532\u0561\u0581\u0565\u056C",
                       L"\u0531\u057E\u057F\u0578\u0574\u0561\u057F \u0568\u0576\u0564\u0578\u0582\u0576\u0565\u056C \u057E\u057D\u057F\u0561\u0570\u0565\u056C\u056B \u057D\u0561\u0580\u0584\u0565\u0580\u056B\u0581",
                       L"\u054A\u0561\u057F\u0580\u0561\u057D\u057F \u0567\u0589 \u0539\u0578\u0572\u0576\u0565\u0584 \u0586\u0561\u0575\u056C\u0565\u0580\u0568 \u0561\u0575\u057D\u057F\u0565\u0572 \u056F\u0561\u0574 \u057D\u0565\u0572\u0574\u0565\u0584 \u00AB\u0548\u0582\u0572\u0561\u0580\u056F\u0565\u056C\u00BB\u0589",
                       L"\u0546\u0561\u056D \u0568\u0576\u057F\u0580\u0565\u0584 \u057D\u0561\u0580\u0584\u0568 \u0581\u0561\u0576\u056F\u0578\u0582\u0574\u0589",
                       L"\u0544\u056B \u0561\u0575\u056C \u0583\u0578\u056D\u0561\u0576\u0581\u0578\u0582\u0574 \u0561\u0577\u056D\u0561\u057F\u0578\u0582\u0574 \u0567\u0589",
                       L"\u0548\u0582\u0572\u0561\u0580\u056F\u057E\u0578\u0582\u0574 \u0567 %ls-\u056B\u0576: %ls  %d%%  %ls/\u057E",
                       L"\u0538\u0576\u0564\u0578\u0582\u0576\u057E\u0578\u0582\u0574 \u0567 %ls-\u056B\u0581: %ls  %d%%  %ls/\u057E",
                       L"%ls-\u0568 (%ls) \u0578\u0582\u0566\u0578\u0582\u0574 \u0567 \u0578\u0582\u0572\u0561\u0580\u056F\u0565\u056C %d \u0562\u0561\u0572\u0561\u0564\u0580\u056B\u0579, %ls\u0589\n\n\u0538\u0576\u0564\u0578\u0582\u0576\u0565\u0574\u0589",
                       L"\u0544\u056B\u0577\u057F \u0568\u0576\u0564\u0578\u0582\u0576\u0565\u056C \u0561\u0575\u057D \u057D\u0561\u0580\u0584\u056B\u0581, \u0561\u057C\u0561\u0576\u0581 \u0570\u0561\u0580\u0581\u0576\u0565\u056C\u0578\u0582\u0589",
                       L"\u0548\u0582\u0572\u0561\u0580\u056F\u057E\u0565\u0581 %ls-\u056B\u0576: %d \u0586\u0561\u0575\u056C, %ls",
                       L"\u0538\u0576\u0564\u0578\u0582\u0576\u057E\u0565\u0581 %ls-\u056B\u0581: %d \u0586\u0561\u0575\u056C, %ls",
                       L"%ls-\u0568 \u0574\u0565\u0580\u056A\u0565\u0581 \u0583\u0578\u056D\u0561\u0576\u0581\u0578\u0582\u0574\u0568",
                       L"\u0549\u0570\u0561\u057B\u0578\u0572\u057E\u0565\u0581 (%ls)", L"\u0549\u0565\u0572\u0561\u0580\u056F\u057E\u0565\u0581",
                       L"\u0548\u0582\u0572\u0561\u0580\u056F\u0565\u056C\u0578\u0582 \u0562\u0561\u0576 \u0579\u056F\u0561",
                       L"%ls-\u056B\u0576 \u0570\u0576\u0561\u0580\u0561\u057E\u0578\u0580 \u0579\u0567 \u056F\u0561\u057A\u057E\u0565\u056C",
                       L"\u0549\u056B \u0570\u0561\u057B\u0578\u0572\u057E\u0565\u056C \u0568\u0576\u0564\u0578\u0582\u0576\u0565\u056C. \u0581\u0561\u0576\u0581\u0561\u0575\u056B\u0576 \u057A\u0578\u0580\u057F\u0568 \u0566\u0562\u0561\u0572\u057E\u0561\u056E \u0567",
                       L"\u0532\u0561\u0581\u0565\u056C", L"\u0535\u056C\u0584", L"\u0535\u056F\u0561\u056F \u0586\u0561\u0575\u056C\u0565\u0580",
                       L"\u0562\u0561\u0572\u0561\u0564\u0580\u056B\u0579", L"IP \u0570\u0561\u057D\u0581\u0565\u0576 \u057D\u056D\u0561\u056C \u0567",
                       L"\u0534\u0565\u057C \u057D\u0561\u0580\u0584\u0565\u0580 \u0579\u056F\u0561\u0576: \u0532\u0561\u0581\u0565\u0584 LocalDrop-\u0568 \u0574\u0575\u0578\u0582\u057D \u057D\u0561\u0580\u0584\u0578\u0582\u0574 (\u0576\u0578\u0582\u0575\u0576 Wi-Fi)\u0589",
                       L"\u0539\u0578\u0572\u0576\u0565\u0584 \u0586\u0561\u0575\u056C\u0565\u0580 \u056F\u0561\u0574 \u0569\u0572\u0569\u0561\u057A\u0561\u0576\u0561\u056F\u0576\u0565\u0580 \u0561\u0575\u057D\u057F\u0565\u0572",
                       L"\u0538\u0576\u057F\u0580\u0565\u0584 \u0569\u0572\u0569\u0561\u057A\u0561\u0576\u0561\u056F\u0568 \u0568\u0576\u0564\u0578\u0582\u0576\u057E\u0561\u056E \u0586\u0561\u0575\u056C\u0565\u0580\u056B \u0570\u0561\u0574\u0561\u0580",
                       L"%d \u0562\u0561\u0572\u0561\u0564\u0580\u056B\u0579 \u0562\u0561\u0581 \u0569\u0578\u0572\u057E\u0565\u0581",
                       L"\u0539\u0578\u0582\u0575\u056C\u0561\u057F\u0580\u0565\u056C Firewall-\u0578\u0582\u0574\u2026", L"Firewall. Windows-\u0568 \u0561\u0564\u0574\u056B\u0576\u056B\u057D\u057F\u0580\u0561\u057F\u0578\u0580\u056B \u0569\u0578\u0582\u0575\u056C\u057F\u057E\u0578\u0582\u0569\u0575\u0578\u0582\u0576 \u0567 \u056D\u0576\u0564\u0580\u0578\u0582\u0574. \u057D\u0565\u0572\u0574\u0565\u0584 \u00AB\u0531\u0575\u0578\u00BB \u0576\u0580\u0561 \u057A\u0561\u057F\u0578\u0582\u0570\u0561\u0576\u0578\u0582\u0574\u0589", L"\u0544\u056B\u0561\u0581\u0578\u0582\u0574 %ls \u0570\u0561\u057D\u0581\u0565\u056B\u0581", L"\u0540\u0565\u057C\u0561\u056D\u0578\u057D\u056B\u0581 \u0586\u0561\u0575\u056C\u0565\u0580 \u057D\u057F\u0561\u0576\u0561\u056C\u0578\u0582 \u0570\u0561\u0574\u0561\u0580 Windows-\u0568 \u057A\u0565\u057F\u0584 \u0567 \u0569\u0578\u0582\u0575\u056C\u0561\u057F\u0580\u056B LocalDrop-\u0568 Firewall-\u0578\u0582\u0574 (\u0562\u0578\u056C\u0578\u0580 \u0581\u0561\u0576\u0581\u0565\u0580\u056B \u0570\u0561\u0574\u0561\u0580)\u0589\n\n\u0539\u0578\u0582\u0575\u056C\u0561\u057F\u0580\u0565\u055E\u056C \u0570\u056B\u0574\u0561\u0589 Windows-\u0568 \u056F\u056D\u0576\u0564\u0580\u056B \u0561\u0564\u0574\u056B\u0576\u056B\u057D\u057F\u0580\u0561\u057F\u0578\u0580\u056B \u0569\u0578\u0582\u0575\u056C\u057F\u057E\u0578\u0582\u0569\u0575\u0578\u0582\u0576\u0589",
                       L"\u0540\u0565\u057C\u0561\u056D\u0578\u057D\u0568 \u0579\u056B \u056F\u0561\u0580\u0578\u0572\u0561\u0576\u0578\u0582\u0574 \u0578\u0582\u0572\u056B\u0572 \u0574\u056B\u0561\u0576\u0561\u056C \u0561\u0575\u057D \u0570\u0561\u0574\u0561\u056F\u0561\u0580\u0563\u0579\u056B\u0576. \u0574\u056B\u0561\u0576\u0578\u0582\u0574 \u0565\u0574 %ls \u0570\u0561\u057D\u0581\u0565\u056B\u0576"};
static const Str* T = &EN;

// ================================================================== state
enum {
  IDC_LBL = 100, IDC_LIST, IDC_SEND_FILES, IDC_SEND_FOLDER, IDC_IP, IDC_ADD, IDC_STATUS, IDC_PROG, IDC_CANCEL,
  IDC_NAME_LBL, IDC_NAME, IDC_DIR_LBL, IDC_DIR, IDC_BROWSE, IDC_OPEN, IDC_AUTO, IDC_LOG, IDC_FW, IDM_OPEN, IDM_EXIT
};
enum { WM_PEERS = WM_APP + 1, WM_ASK, WM_FINISHED, WM_TRAY, WM_CONN };

static HINSTANCE g_inst;
static HWND g_hwnd, g_list, g_status, g_prog, g_cancel, g_name, g_dir, g_auto, g_log, g_ip, g_lblDev, g_nameLbl, g_dirLbl;
static HWND g_btnFiles, g_btnFolder, g_btnAdd, g_btnBrowse, g_btnOpen, g_btnFw;
static HFONT g_font;
static HICON g_icon;
static int g_dpi = 96;
static bool g_inTray = false;

static std::mutex g_setMu;
static Settings g_set;
static std::wstring g_settingsPath;
static Discovery* g_disc = nullptr;
static TcpListener g_listener;
static std::thread g_acceptThread;
static std::atomic<bool> g_quit{false}, g_busy{false}, g_cancelFlag{false}, g_outgoing{false};
static std::mutex g_xferMu;
static TcpStream* g_active = nullptr;
static std::wstring g_curName, g_curPeer;
static std::atomic<uint64_t> g_done{0}, g_total{0};
static std::atomic<int64_t> g_startMs{0};
static std::vector<Peer> g_peers, g_manual;
static std::vector<std::wstring> g_rows;

static int S(int v) { return MulDiv(v, g_dpi, 96); }

static std::string U8(const std::wstring& w) {
  if (w.empty()) return std::string();
  int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), nullptr, 0, nullptr, nullptr);
  std::string s(size_t(n), '\0');
  WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), &s[0], n, nullptr, nullptr);
  return s;
}
static std::wstring W(const std::string& s) {
  if (s.empty()) return std::wstring();
  int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
  std::wstring w(size_t(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), &w[0], n);
  return w;
}
static std::wstring fmt(const wchar_t* f, ...) {
  wchar_t buf[1024];
  va_list ap;
  va_start(ap, f);
  _vsnwprintf(buf, 1023, f, ap);
  va_end(ap);
  buf[1023] = 0;
  return buf;
}
static std::wstring size_text(uint64_t b) {
  const wchar_t* u[] = {L"B", L"KB", L"MB", L"GB", L"TB"};
  double v = double(b);
  int i = 0;
  while (v >= 1024 && i < 4) { v /= 1024; i++; }
  return fmt(i == 0 ? L"%.0f %ls" : L"%.1f %ls", v, u[i]);
}
static const wchar_t* platform_name(uint8_t p) { return p == P_WINDOWS ? L"Windows" : p == P_ANDROID ? L"Android" : p == P_LINUX ? L"Linux" : L"?"; }

static Settings settings_copy() { std::lock_guard<std::mutex> g(g_setMu); return g_set; }

static void save_settings() {
  std::lock_guard<std::mutex> g(g_setMu);
  write_text_file(U8(g_settingsPath), settings_to_text(g_set));
}

static void log_line(const std::wstring& text) {
  SYSTEMTIME st;
  GetLocalTime(&st);
  std::wstring line = fmt(L"%02d:%02d  ", st.wHour, st.wMinute) + text + L"\r\n";
  int len = GetWindowTextLengthW(g_log);
  if (len > 30000) {  // keep the log short
    SendMessageW(g_log, EM_SETSEL, 0, 10000);
    SendMessageW(g_log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(L""));
    len = GetWindowTextLengthW(g_log);
  }
  SendMessageW(g_log, EM_SETSEL, WPARAM(len), LPARAM(len));
  SendMessageW(g_log, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(line.c_str()));
}

// ================================================================== tray
static void tray_add() {
  NOTIFYICONDATAW n{};
  n.cbSize = sizeof n;
  n.hWnd = g_hwnd;
  n.uID = 1;
  n.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
  n.uCallbackMessage = WM_TRAY;
  n.hIcon = g_icon;
  lstrcpyW(n.szTip, L"LocalDrop");
  Shell_NotifyIconW(NIM_ADD, &n);
  g_inTray = true;
}
static void tray_remove() {
  if (!g_inTray) return;
  NOTIFYICONDATAW n{};
  n.cbSize = sizeof n;
  n.hWnd = g_hwnd;
  n.uID = 1;
  Shell_NotifyIconW(NIM_DELETE, &n);
  g_inTray = false;
}
static void tray_balloon(const std::wstring& text) {
  if (!g_inTray) return;
  NOTIFYICONDATAW n{};
  n.cbSize = sizeof n;
  n.hWnd = g_hwnd;
  n.uID = 1;
  n.uFlags = NIF_INFO;
  lstrcpynW(n.szInfoTitle, L"LocalDrop", 63);
  lstrcpynW(n.szInfo, text.c_str(), 255);
  n.dwInfoFlags = NIIF_INFO;
  Shell_NotifyIconW(NIM_MODIFY, &n);
}
static void show_window() {
  tray_remove();
  ShowWindow(g_hwnd, SW_SHOW);
  ShowWindow(g_hwnd, SW_RESTORE);
  SetForegroundWindow(g_hwnd);
}

// ================================================================== device list
static void refresh_list() {
  std::vector<Peer> all = g_disc ? g_disc->peers() : std::vector<Peer>();
  for (const Peer& m : g_manual) {
    bool dup = false;
    for (const Peer& p : all) dup = dup || (p.ip == m.ip && p.port == m.port);
    if (!dup) all.push_back(m);
  }
  std::sort(all.begin(), all.end(), [](const Peer& a, const Peer& b) { return a.dev.name < b.dev.name; });
  int sel = int(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
  std::string selKey = (sel >= 0 && size_t(sel) < g_peers.size()) ? g_peers[size_t(sel)].ip + ":" + std::to_string(g_peers[size_t(sel)].port) : "";
  std::vector<std::wstring> rows;
  for (const Peer& p : all) rows.push_back(W(p.dev.name) + L"   -   " + platform_name(p.dev.platform) + L"   -   " + W(p.ip));
  bool same = rows == g_rows && all.size() == g_peers.size();
  g_peers = all;
  if (!same) {
    g_rows = rows;
    SendMessageW(g_list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_list, LB_RESETCONTENT, 0, 0);
    int newSel = -1;
    for (size_t i = 0; i < all.size(); i++) {
      SendMessageW(g_list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(rows[i].c_str()));
      if (all[i].ip + ":" + std::to_string(all[i].port) == selKey) newSel = int(i);
    }
    if (newSel < 0 && all.size() == 1) newSel = 0;  // a single device: already selected
    if (newSel >= 0) SendMessageW(g_list, LB_SETCURSEL, WPARAM(newSel), 0);
    SendMessageW(g_list, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_list, nullptr, TRUE);
  }
  if (all.empty() && !g_busy) SetWindowTextW(g_status, T->noPeers);
  else if (!g_busy && GetWindowTextLengthW(g_status) > 0) {
    wchar_t cur[300];
    GetWindowTextW(g_status, cur, 300);
    if (lstrcmpW(cur, T->noPeers) == 0) SetWindowTextW(g_status, T->ready);
  }
}

// ================================================================== transfers
struct WinProgress : Progress {
  void on_progress(uint64_t d, uint64_t t, const std::string& name) override {
    g_done = d;
    g_total = t;
    if (!name.empty()) {
      std::lock_guard<std::mutex> g(g_xferMu);
      g_curName = W(name);
    }
  }
  bool cancelled() override { return g_cancelFlag; }
};

struct FinishInfo {
  bool incoming;
  Result result;
  uint8_t reason;
  std::wstring peer;
  uint32_t files;
  uint64_t bytes;
  size_t skipped;
};

static void post_finish(const FinishInfo& fi) { PostMessageW(g_hwnd, WM_FINISHED, 0, reinterpret_cast<LPARAM>(new FinishInfo(fi))); }

static void begin_transfer(bool outgoing, const std::wstring& peer, TcpStream* s) {
  g_cancelFlag = false;
  g_outgoing = outgoing;
  g_done = 0;
  g_total = 0;
  g_startMs = now_ms();
  std::lock_guard<std::mutex> g(g_xferMu);
  g_active = s;
  g_curPeer = peer;
  g_curName.clear();
}
static void end_transfer() {
  std::lock_guard<std::mutex> g(g_xferMu);
  g_active = nullptr;
}

static void send_worker(Peer peer, std::vector<std::string> paths) {
  FinishInfo fi{false, Result::IoError, 0, W(peer.dev.name), 0, 0, 0};
  SendPlan plan = build_send_plan(paths);
  fi.skipped = plan.skipped;
  if (plan.entries.empty()) {
    fi.result = Result::ProtocolError;
    fi.reason = 200;  // nothing to send
    post_finish(fi);
    return;
  }
  auto c = tcp_connect(peer.ip, peer.port, 5000);
  if (!c) {
    fi.reason = 201;  // cannot connect
    post_finish(fi);
    return;
  }
  c->set_timeouts(180000, 30000);  // the other person may need time to press "Accept"
  begin_transfer(true, fi.peer, c.get());
  g_total = plan.totalBytes;
  auto src = make_disk_source(plan);
  WinProgress pr;
  DeviceInfo me = settings_copy().self, pe;
  uint8_t why = 0;
  fi.result = send_transfer(*c, me, plan.entries, *src, pr, &pe, &why);
  end_transfer();
  fi.reason = why;
  fi.files = uint32_t(plan.fileCount);
  fi.bytes = g_done;
  if (!pe.name.empty()) fi.peer = W(pe.name);
  post_finish(fi);
}

struct AskReq {
  const Incoming* in;
  bool accept = false;
};

// pulled = true: WE opened this connection because the phone could not connect to us and asked us to; the phone is the
// sender, so the first message is M_PULL with its token, then everything is as usual (we receive).
static void incoming_worker(std::shared_ptr<TcpStream> c, bool pulled = false, uint64_t pullToken = 0) {
  c->set_timeouts(60000, 30000);
  bool wasBusy = g_busy.exchange(true);
  if (pulled) {
    if (wasBusy) return;  // another transfer is running: the phone asks again for a while
    Writer w;
    w.u64(pullToken);
    if (!send_message(*c, M_PULL, w.b)) {
      g_busy = false;
      return;
    }
  }
  Settings st = settings_copy();
  FinishInfo fi{true, Result::IoError, 0, W(c->peer_ip), 0, 0, 0};
  std::error_code ec;
  std::filesystem::create_directories(path_from_utf8(st.receiveDir), ec);
  auto sink = make_disk_sink(st.receiveDir);
  if (!wasBusy) begin_transfer(false, fi.peer, c.get());
  WinProgress pr;
  Incoming info;
  auto ask = [&](const Incoming& in) -> bool {
    if (wasBusy) return false;  // one transfer at a time
    {
      std::lock_guard<std::mutex> g(g_xferMu);
      g_curPeer = W(in.peer.name);
    }
    g_total = in.totalBytes;
    if (st.autoAccept && st.is_trusted(in.peer.id)) return true;
    AskReq req{&in, false};
    SendMessageW(g_hwnd, WM_ASK, 0, reinterpret_cast<LPARAM>(&req));
    return req.accept;
  };
  fi.result = receive_transfer(*c, st.self, ask, *sink, pr, &info);
  if (!wasBusy) end_transfer();
  if (!info.peer.name.empty()) fi.peer = W(info.peer.name);
  fi.files = uint32_t(info.fileCount);
  fi.bytes = g_done;
  if (wasBusy) return;  // a second, refused transfer is not worth a message
  post_finish(fi);
}

static std::set<uint64_t> g_pulled;
static std::mutex g_pullMu;

// The phone could not connect to this PC (firewall, router, network type...) and asks, by UDP, that we connect to it:
// a connection opened from this side is nearly always allowed, and files can flow through it in either direction.
static void on_pull_request(const std::string& ip, uint16_t port, uint64_t token) {
  if (g_busy || g_quit) return;
  {
    std::lock_guard<std::mutex> g(g_pullMu);
    if (g_pulled.count(token)) return;  // the phone repeats the request for ~25 s
    if (g_pulled.size() > 64) g_pulled.clear();
    g_pulled.insert(token);
  }
  PostMessageW(g_hwnd, WM_CONN, 1, reinterpret_cast<LPARAM>(new std::wstring(W(ip))));
  std::thread([ip, port, token] {
    auto c = tcp_connect(ip, port, 5000);
    if (!c) {
      std::lock_guard<std::mutex> g(g_pullMu);
      g_pulled.erase(token);  // the next request may try again
      return;
    }
    incoming_worker(std::shared_ptr<TcpStream>(c.release()), true, token);
  }).detach();
}

static void accept_loop() {
  while (!g_quit) {
    auto c = g_listener.accept(500);
    if (!c) continue;
    std::shared_ptr<TcpStream> sp(c.release());
    PostMessageW(g_hwnd, WM_CONN, 0, reinterpret_cast<LPARAM>(new std::wstring(W(sp->peer_ip))));
    std::thread([sp] { incoming_worker(sp); }).detach();
  }
}

static void start_send(const std::vector<std::string>& paths) {
  int sel = int(SendMessageW(g_list, LB_GETCURSEL, 0, 0));
  if (sel < 0 || size_t(sel) >= g_peers.size()) {
    SetWindowTextW(g_status, T->pickDevice);
    return;
  }
  if (paths.empty()) return;
  if (g_busy.exchange(true)) {
    SetWindowTextW(g_status, T->busy);
    return;
  }
  Peer p = g_peers[size_t(sel)];
  std::thread(send_worker, p, paths).detach();
}

// ================================================================== dialogs
static std::vector<std::string> choose_files() {
  std::vector<wchar_t> buf(65536, 0);
  OPENFILENAMEW o{};
  o.lStructSize = sizeof o;
  o.hwndOwner = g_hwnd;
  o.lpstrFile = buf.data();
  o.nMaxFile = DWORD(buf.size());
  o.Flags = OFN_ALLOWMULTISELECT | OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
  std::vector<std::string> out;
  if (!GetOpenFileNameW(&o)) return out;
  std::wstring first = buf.data();
  const wchar_t* p = buf.data() + first.size() + 1;
  if (*p == 0) {
    out.push_back(U8(first));  // a single file: the full path
  } else {
    while (*p) {
      std::wstring name = p;
      out.push_back(U8(first + L"\\" + name));
      p += name.size() + 1;
    }
  }
  return out;
}

static std::wstring choose_folder(const wchar_t* title) {
  BROWSEINFOW b{};
  b.hwndOwner = g_hwnd;
  b.lpszTitle = title;
  b.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
  PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&b);
  if (!pidl) return std::wstring();
  wchar_t path[MAX_PATH * 2] = L"";
  bool ok = SHGetPathFromIDListW(pidl, path) != 0;
  CoTaskMemFree(pidl);
  return ok ? std::wstring(path) : std::wstring();
}

// ================================================================== firewall
// A rule for this program on ALL network types (home, work, public). Needs administrator permission: Windows shows its
// own question. (The installer does the same; this is for the portable exe and for a changed network type.)
static void request_firewall_rule() {
  wchar_t exe[MAX_PATH * 2] = L"";
  GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
  std::wstring params = L"/c netsh advfirewall firewall delete rule name=LocalDrop >nul 2>&1 & "
                        L"netsh advfirewall firewall add rule name=LocalDrop dir=in action=allow program=\"" + std::wstring(exe) +
                        L"\" enable=yes profile=any";
  ShellExecuteW(g_hwnd, L"runas", L"cmd.exe", params.c_str(), nullptr, SW_HIDE);
  log_line(T->fwLog);
}

// ================================================================== window
static void layout() {
  RECT rc;
  GetClientRect(g_hwnd, &rc);
  int w = rc.right, h = rc.bottom, m = S(12), gap = S(8), rowH = S(26);
  int y = m;
  auto put = [](HWND c, int x, int yy, int ww, int hh) { MoveWindow(c, x, yy, ww, hh, TRUE); };
  put(g_lblDev, m, y, w - 2 * m, S(18));
  y += S(22);
  int listH = std::max(S(90), std::min(S(200), h * 26 / 100));
  put(g_list, m, y, w - 2 * m, listH);
  y += listH + gap;
  int bw = (w - 2 * m - gap) / 2;
  put(g_btnFiles, m, y, bw, S(34));
  put(g_btnFolder, m + bw + gap, y, bw, S(34));
  y += S(34) + gap;
  put(g_ip, m, y, w - 2 * m - S(90) - gap, rowH);
  put(g_btnAdd, w - m - S(90), y, S(90), rowH);
  y += rowH + gap + S(4);
  put(g_status, m, y, w - 2 * m, S(18));
  y += S(20);
  put(g_prog, m, y, w - 2 * m - S(100) - gap, S(18));
  put(g_cancel, w - m - S(100), y - S(4), S(100), S(26));
  y += S(26) + gap;
  put(g_nameLbl, m, y + S(4), S(120), S(18));
  put(g_name, m + S(124), y, w - 2 * m - S(124), rowH);
  y += rowH + gap;
  put(g_dirLbl, m, y, w - 2 * m, S(18));
  y += S(20);
  put(g_dir, m, y, w - 2 * m - 2 * S(90) - 2 * gap, rowH);
  put(g_btnBrowse, w - m - 2 * S(90) - gap, y, S(90), rowH);
  put(g_btnOpen, w - m - S(90), y, S(90), rowH);
  y += rowH + gap;
  put(g_auto, m, y, w - 2 * m - S(190) - gap, S(22));
  put(g_btnFw, w - m - S(190), y - S(2), S(190), S(26));
  y += S(26) + gap;
  put(g_log, m, y, w - 2 * m, std::max(S(40), h - y - m));
}

static HWND mk(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
  return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, g_hwnd, reinterpret_cast<HMENU>(INT_PTR(id)), g_inst, nullptr);
}

static BOOL CALLBACK set_font_proc(HWND h, LPARAM) {
  SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(g_font), TRUE);
  return TRUE;
}

static void create_controls() {
  NONCLIENTMETRICSW ncm{};
  ncm.cbSize = sizeof ncm;
  SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof ncm, &ncm, 0);
  g_font = CreateFontIndirectW(&ncm.lfMessageFont);
  g_lblDev = mk(L"STATIC", T->devices, 0, IDC_LBL);
  g_list = mk(L"LISTBOX", L"", LBS_NOTIFY | WS_VSCROLL | WS_TABSTOP, IDC_LIST, WS_EX_CLIENTEDGE);
  g_btnFiles = mk(L"BUTTON", T->sendFiles, BS_PUSHBUTTON | WS_TABSTOP, IDC_SEND_FILES);
  g_btnFolder = mk(L"BUTTON", T->sendFolder, BS_PUSHBUTTON | WS_TABSTOP, IDC_SEND_FOLDER);
  g_ip = mk(L"EDIT", L"", ES_AUTOHSCROLL | WS_TABSTOP, IDC_IP, WS_EX_CLIENTEDGE);
  SendMessageW(g_ip, EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(T->ipHint));
  g_btnAdd = mk(L"BUTTON", T->add, BS_PUSHBUTTON | WS_TABSTOP, IDC_ADD);
  g_status = mk(L"STATIC", T->ready, SS_ENDELLIPSIS, IDC_STATUS);
  g_prog = mk(PROGRESS_CLASSW, L"", 0, IDC_PROG);
  SendMessageW(g_prog, PBM_SETRANGE32, 0, 1000);
  g_cancel = mk(L"BUTTON", T->cancel, BS_PUSHBUTTON | WS_TABSTOP, IDC_CANCEL);
  EnableWindow(g_cancel, FALSE);
  g_nameLbl = mk(L"STATIC", T->devName, 0, IDC_NAME_LBL);
  g_name = mk(L"EDIT", W(settings_copy().self.name).c_str(), ES_AUTOHSCROLL | WS_TABSTOP, IDC_NAME, WS_EX_CLIENTEDGE);
  SendMessageW(g_name, EM_LIMITTEXT, 40, 0);
  g_dirLbl = mk(L"STATIC", T->saveTo, 0, IDC_DIR_LBL);
  g_dir = mk(L"EDIT", W(settings_copy().receiveDir).c_str(), ES_AUTOHSCROLL | ES_READONLY, IDC_DIR, WS_EX_CLIENTEDGE);
  g_btnBrowse = mk(L"BUTTON", T->browse, BS_PUSHBUTTON | WS_TABSTOP, IDC_BROWSE);
  g_btnOpen = mk(L"BUTTON", T->open, BS_PUSHBUTTON | WS_TABSTOP, IDC_OPEN);
  g_auto = mk(L"BUTTON", T->autoAccept, BS_AUTOCHECKBOX | WS_TABSTOP, IDC_AUTO);
  SendMessageW(g_auto, BM_SETCHECK, settings_copy().autoAccept ? BST_CHECKED : BST_UNCHECKED, 0);
  g_btnFw = mk(L"BUTTON", T->fwButton, BS_PUSHBUTTON | WS_TABSTOP, IDC_FW);
  g_log = mk(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL, IDC_LOG, WS_EX_CLIENTEDGE);
  EnumChildWindows(g_hwnd, set_font_proc, 0);
  layout();
}

static void update_progress_ui() {
  if (!g_busy) return;
  uint64_t done = g_done, total = g_total;
  int pct = total ? int(std::min<uint64_t>(100, done * 100 / total)) : 0;
  SendMessageW(g_prog, PBM_SETPOS, WPARAM(total ? done * 1000 / total : 0), 0);
  double secs = double(now_ms() - g_startMs) / 1000.0;
  std::wstring speed = size_text(secs > 0.2 ? uint64_t(double(done) / secs) : 0);
  std::wstring name, peer;
  {
    std::lock_guard<std::mutex> g(g_xferMu);
    name = g_curName;
    peer = g_curPeer;
  }
  size_t slash = name.find_last_of(L'/');
  if (slash != std::wstring::npos) name = name.substr(slash + 1);
  SetWindowTextW(g_status, fmt(g_outgoing ? T->sending : T->receiving, peer.c_str(), name.c_str(), pct, speed.c_str()).c_str());
  EnableWindow(g_cancel, TRUE);
}

static void on_finished(FinishInfo* fi) {
  std::wstring text;
  bool ok = fi->result == Result::Ok;
  if (ok) text = fmt(fi->incoming ? T->receivedOk : T->sentOk, fi->peer.c_str(), int(fi->files), size_text(fi->bytes).c_str());
  else if (fi->result == Result::Rejected) text = fmt(T->declined, fi->peer.c_str());
  else if (fi->result == Result::Cancelled || g_cancelFlag) text = T->cancelled;
  else if (!fi->incoming && fi->reason == 200) text = T->nothing;
  else if (!fi->incoming && fi->reason == 201) text = fmt(T->noConnect, fi->peer.c_str());
  else text = fmt(T->failed, W(result_name(fi->result)).c_str());
  if (fi->skipped) text += L"  (" + fmt(T->skipped, int(fi->skipped)) + L")";
  log_line(text);
  SetWindowTextW(g_status, text.c_str());
  SendMessageW(g_prog, PBM_SETPOS, ok ? 1000 : 0, 0);
  EnableWindow(g_cancel, FALSE);
  g_busy = false;
  if (IsWindowVisible(g_hwnd) == FALSE) tray_balloon(text);
  else if (ok && fi->incoming) FlashWindow(g_hwnd, TRUE);
  delete fi;
}

static void on_ask(AskReq* req) {
  const Incoming& in = *req->in;
  std::wstring text = fmt(T->ask, W(in.peer.name).c_str(), platform_name(in.peer.platform), int(in.fileCount), size_text(in.totalBytes).c_str());
  HWND owner = IsWindowVisible(g_hwnd) ? g_hwnd : nullptr;
  if (owner) FlashWindow(g_hwnd, TRUE);
  req->accept = MessageBoxW(owner, text.c_str(), T->askTitle, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST) == IDYES;
  if (req->accept && !settings_copy().is_trusted(in.peer.id)) {
    if (MessageBoxW(owner, T->trustAsk, T->askTitle, MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST) == IDYES) {
      {
        std::lock_guard<std::mutex> g(g_setMu);
        g_set.add_trusted(in.peer);
      }
      save_settings();
    }
  }
}

static void apply_name() {
  wchar_t buf[64];
  GetWindowTextW(g_name, buf, 64);
  std::string name = clean_name(U8(buf));
  {
    std::lock_guard<std::mutex> g(g_setMu);
    if (g_set.self.name == name) return;
    g_set.self.name = name;
  }
  save_settings();
  if (g_disc) g_disc->update_self(settings_copy().self);
}

static void add_manual_ip() {
  wchar_t buf[64];
  GetWindowTextW(g_ip, buf, 64);
  std::string s = U8(buf);
  uint16_t port = kDefaultTcpPort;
  size_t colon = s.find(':');
  if (colon != std::string::npos) {
    int p = std::atoi(s.substr(colon + 1).c_str());
    if (p < 1 || p > 65535) { SetWindowTextW(g_status, T->badIp); return; }
    port = uint16_t(p);
    s = s.substr(0, colon);
  }
  unsigned a, b, c, d;
  char tail;
  if (std::sscanf(s.c_str(), "%u.%u.%u.%u%c", &a, &b, &c, &d, &tail) != 4 || a > 255 || b > 255 || c > 255 || d > 255) {
    SetWindowTextW(g_status, T->badIp);
    return;
  }
  Peer p;
  p.dev.name = s;
  p.dev.platform = '?';
  p.ip = s;
  p.port = port;
  g_manual.push_back(p);
  SetWindowTextW(g_ip, L"");
  refresh_list();
}

static void cancel_transfer() {
  g_cancelFlag = true;
  std::lock_guard<std::mutex> g(g_xferMu);
  if (g_active) g_active->abort();
}

static void drop_files(HDROP drop) {
  UINT n = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
  std::vector<std::string> paths;
  for (UINT i = 0; i < n; i++) {
    UINT len = DragQueryFileW(drop, i, nullptr, 0);
    std::wstring w(len + 1, L'\0');
    DragQueryFileW(drop, i, &w[0], len + 1);
    w.resize(len);
    paths.push_back(U8(w));
  }
  DragFinish(drop);
  start_send(paths);
}

static LRESULT CALLBACK wnd_proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_CREATE:
      g_hwnd = h;
      return 0;
    case WM_SIZE:
      if (wp == SIZE_MINIMIZED) {
        ShowWindow(h, SW_HIDE);
        tray_add();
      } else if (g_list) {
        layout();
      }
      return 0;
    case WM_GETMINMAXINFO: {
      auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
      mm->ptMinTrackSize.x = S(500);
      mm->ptMinTrackSize.y = S(600);
      return 0;
    }
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case IDC_SEND_FILES: start_send(choose_files()); break;
        case IDC_SEND_FOLDER: {
          std::wstring f = choose_folder(T->sendFolder);
          if (!f.empty()) start_send({U8(f)});
          break;
        }
        case IDC_ADD: add_manual_ip(); break;
        case IDC_FW: request_firewall_rule(); break;
        case IDC_CANCEL: cancel_transfer(); break;
        case IDC_BROWSE: {
          std::wstring f = choose_folder(T->folderPick);
          if (!f.empty()) {
            {
              std::lock_guard<std::mutex> g(g_setMu);
              g_set.receiveDir = U8(f);
            }
            save_settings();
            SetWindowTextW(g_dir, f.c_str());
          }
          break;
        }
        case IDC_OPEN: {
          std::wstring d = W(settings_copy().receiveDir);
          std::error_code ec;
          std::filesystem::create_directories(std::filesystem::path(d), ec);
          ShellExecuteW(h, L"open", d.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
          break;
        }
        case IDC_AUTO:
          {
            std::lock_guard<std::mutex> g(g_setMu);
            g_set.autoAccept = SendMessageW(g_auto, BM_GETCHECK, 0, 0) == BST_CHECKED;
          }
          save_settings();
          break;
        case IDC_NAME:
          if (HIWORD(wp) == EN_KILLFOCUS) apply_name();
          break;
        case IDM_OPEN: show_window(); break;
        case IDM_EXIT: DestroyWindow(h); break;
      }
      return 0;
    case WM_DROPFILES: drop_files(reinterpret_cast<HDROP>(wp)); return 0;
    case WM_PEERS: refresh_list(); return 0;
    case WM_CONN: {
      std::unique_ptr<std::wstring> ip(reinterpret_cast<std::wstring*>(lp));
      log_line(fmt(wp ? T->pullFrom : T->connFrom, ip->c_str()));
      return 0;
    }
    case WM_ASK: on_ask(reinterpret_cast<AskReq*>(lp)); return 0;
    case WM_FINISHED: on_finished(reinterpret_cast<FinishInfo*>(lp)); return 0;
    case WM_TIMER:
      refresh_list();
      update_progress_ui();
      return 0;
    case WM_TRAY:
      if (LOWORD(lp) == WM_LBUTTONUP || LOWORD(lp) == WM_LBUTTONDBLCLK) {
        show_window();
      } else if (LOWORD(lp) == WM_RBUTTONUP) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, IDM_OPEN, T->menuOpen);
        AppendMenuW(m, MF_STRING, IDM_EXIT, T->menuExit);
        POINT pt;
        GetCursorPos(&pt);
        SetForegroundWindow(h);
        TrackPopupMenu(m, TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
        DestroyMenu(m);
      }
      return 0;
    case WM_CLOSE: DestroyWindow(h); return 0;
    case WM_DESTROY:
      apply_name();
      tray_remove();
      g_quit = true;
      cancel_transfer();
      PostQuitMessage(0);
      return 0;
  }
  return DefWindowProcW(h, msg, wp, lp);
}

static std::wstring known_folder(const KNOWNFOLDERID& id) {
  PWSTR p = nullptr;
  std::wstring out;
  if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) out = p;
  CoTaskMemFree(p);
  return out;
}

static void load_settings() {
  g_settingsPath = known_folder(FOLDERID_RoamingAppData) + L"\\LocalDrop\\settings.ini";
  std::lock_guard<std::mutex> g(g_setMu);
  g_set.self.platform = P_WINDOWS;
  wchar_t pc[MAX_COMPUTERNAME_LENGTH + 1] = L"";
  DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
  GetComputerNameW(pc, &n);
  g_set.self.name = clean_name(U8(pc));
  std::wstring dl = known_folder(FOLDERID_Downloads);
  if (dl.empty()) dl = known_folder(FOLDERID_Profile) + L"\\Downloads";
  g_set.receiveDir = U8(dl + L"\\LocalDrop");
  std::string text;
  read_text_file(U8(g_settingsPath), &text);
  settings_from_text(text, &g_set);
  g_set.self.platform = P_WINDOWS;
  ensure_device_id(&g_set);
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int show) {
  g_inst = inst;
  HANDLE once = CreateMutexW(nullptr, TRUE, L"Local\\LocalDropSingleInstance");
  if (GetLastError() == ERROR_ALREADY_EXISTS) {
    HWND other = FindWindowW(L"LocalDropWindow", nullptr);
    if (other) {
      ShowWindow(other, SW_SHOW);
      ShowWindow(other, SW_RESTORE);
      SetForegroundWindow(other);
    }
    return 0;
  }
  if ((GetUserDefaultUILanguage() & 0x3FF) == LANG_ARMENIAN) T = &HY;
  INITCOMMONCONTROLSEX icc{sizeof icc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
  InitCommonControlsEx(&icc);
  OleInitialize(nullptr);
  net_init();
  HDC dc = GetDC(nullptr);
  g_dpi = GetDeviceCaps(dc, LOGPIXELSX);
  ReleaseDC(nullptr, dc);
  load_settings();
  save_settings();

  g_icon = LoadIconW(inst, MAKEINTRESOURCEW(1));
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.lpfnWndProc = wnd_proc;
  wc.hInstance = inst;
  wc.hIcon = g_icon;
  wc.hIconSm = g_icon;
  wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
  wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
  wc.lpszClassName = L"LocalDropWindow";
  RegisterClassExW(&wc);
  g_hwnd = CreateWindowExW(WS_EX_ACCEPTFILES, wc.lpszClassName, L"LocalDrop", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, S(560), S(700),
                           nullptr, nullptr, inst, nullptr);
  create_controls();

  Settings st = settings_copy();
  static Discovery disc;
  g_disc = &disc;
  disc.set_on_pull(on_pull_request);
  bool discOk = disc.start(st.self, st.tcpPort, [] { PostMessageW(g_hwnd, WM_PEERS, 0, 0); });
  bool listenOk = g_listener.open(st.tcpPort);
  if (listenOk) g_acceptThread = std::thread(accept_loop);
  log_line(listenOk ? fmt(L"%ls  -  %ls:%d", W(st.self.name).c_str(), L"TCP", int(st.tcpPort)) : std::wstring(T->listenFail));
  if (!discOk) log_line(L"UDP " + std::to_wstring(kDiscoveryPort) + L": port is in use");
  for (const auto& a : local_ipv4_addresses()) log_line(L"IP " + W(a.ip));
  SetTimer(g_hwnd, 1, 500, nullptr);
  ShowWindow(g_hwnd, show);
  UpdateWindow(g_hwnd);

  if (!st.firewallAsked) {
    {
      std::lock_guard<std::mutex> g(g_setMu);
      g_set.firewallAsked = true;
    }
    save_settings();
    wchar_t exe[MAX_PATH * 2] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    bool installed = std::wstring(exe).find(L"\\Program Files") != std::wstring::npos;  // the installer made the rule
    if (!installed && MessageBoxW(g_hwnd, T->fwAsk, L"LocalDrop", MB_YESNO | MB_ICONQUESTION) == IDYES) request_firewall_rule();
  }

  MSG m;
  while (GetMessageW(&m, nullptr, 0, 0) > 0) {
    if (!IsDialogMessageW(g_hwnd, &m)) {
      TranslateMessage(&m);
      DispatchMessageW(&m);
    }
  }
  g_quit = true;
  disc.stop();
  g_listener.close();
  if (g_acceptThread.joinable()) g_acceptThread.join();
  if (once) CloseHandle(once);
  return 0;
}
