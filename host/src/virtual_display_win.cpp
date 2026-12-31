#include "virtual_display_win.h"

#include <setupapi.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "virtual_display_ids.h"

namespace dk {

namespace {

std::wstring folder() {
  wchar_t exe[MAX_PATH * 2] = L"";
  GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
  std::wstring s = exe;
  return s.substr(0, s.find_last_of(L'\\'));
}

bool is_64bit_windows() {
  typedef BOOL(WINAPI * Fn)(HANDLE, PBOOL);
  HMODULE k = GetModuleHandleW(L"kernel32.dll");
  auto fn = k ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(k, "IsWow64Process"))) : nullptr;
  BOOL wow = FALSE;
  return sizeof(void*) == 8 || (fn && fn(GetCurrentProcess(), &wow) && wow);
}

std::wstring helper_path() { return folder() + (is_64bit_windows() ? L"\\LocalDeskDisplay64.exe" : L"\\LocalDeskDisplay.exe"); }

bool run_task(const wchar_t* name) {
  std::wstring cmd = std::wstring(L"schtasks.exe /Run /TN \"") + name + L"\"";
  std::vector<wchar_t> c(cmd.begin(), cmd.end());
  c.push_back(0);
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return false;
  DWORD code = 1;
  WaitForSingleObject(pi.hProcess, 8000);
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return code == 0;
}

bool run_elevated(const wchar_t* args, HWND owner, DWORD* code) {
  std::wstring exe = helper_path();
  SHELLEXECUTEINFOW info{};
  info.cbSize = sizeof info;
  info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  info.hwnd = owner;
  info.lpVerb = L"runas";
  info.lpFile = exe.c_str();
  info.lpParameters = args;
  info.nShow = SW_HIDE;
  if (!ShellExecuteExW(&info) || !info.hProcess) {
    if (code) *code = GetLastError();
    return false;
  }
  WaitForSingleObject(info.hProcess, 120000);
  DWORD c = 1;
  GetExitCodeProcess(info.hProcess, &c);
  CloseHandle(info.hProcess);
  if (code) *code = c;
  return c == 0;
}

bool wait_screen(bool present, int ms) {
  for (int t = 0; t <= ms; t += 100) {
    if (vd_screen_present() == present) return true;
    Sleep(100);
  }
  return false;
}

// the device name ("\\.\DISPLAY2") of our virtual screen, empty when it is not there
std::wstring screen_device() {
  DISPLAY_DEVICEW d{};
  d.cb = sizeof d;
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); i++) {
    if (wcsncmp(d.DeviceString, kDisplayName, wcslen(kDisplayName)) != 0) continue;
    DEVMODEW m{};
    m.dmSize = sizeof m;
    if ((d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || EnumDisplaySettingsW(d.DeviceName, ENUM_CURRENT_SETTINGS, &m)) return d.DeviceName;
  }
  return std::wstring();
}

}  // namespace

bool vd_windows_supported() {
  typedef LONG(WINAPI * Fn)(OSVERSIONINFOW*);
  HMODULE n = GetModuleHandleW(L"ntdll.dll");
  auto fn = n ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(n, "RtlGetVersion"))) : nullptr;
  OSVERSIONINFOW v{};
  v.dwOSVersionInfoSize = sizeof v;
  return fn && fn(&v) == 0 && v.dwMajorVersion >= 10;
}

bool vd_installed() {
  HDEVINFO set = SetupDiGetClassDevsW(&kDisplayInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (set == INVALID_HANDLE_VALUE) return false;
  SP_DEVICE_INTERFACE_DATA i{};
  i.cbSize = sizeof i;
  bool ok = SetupDiEnumDeviceInterfaces(set, nullptr, &kDisplayInterface, 0, &i) != 0;
  SetupDiDestroyDeviceInfoList(set);
  return ok;
}

bool vd_screen_present() {
  DISPLAY_DEVICEW d{};
  d.cb = sizeof d;
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); i++)
    if (wcsncmp(d.DeviceString, kDisplayName, wcslen(kDisplayName)) == 0 && (d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) return true;
  return false;
}

bool vd_screen_area(RECT* r) {
  DISPLAY_DEVICEW d{};
  d.cb = sizeof d;
  for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); i++) {
    if (wcsncmp(d.DeviceString, kDisplayName, wcslen(kDisplayName)) != 0 || !(d.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP)) continue;
    DEVMODEW m{};
    m.dmSize = sizeof m;
    if (!EnumDisplaySettingsW(d.DeviceName, ENUM_CURRENT_SETTINGS, &m)) continue;
    *r = {m.dmPosition.x, m.dmPosition.y, LONG(m.dmPosition.x + LONG(m.dmPelsWidth)), LONG(m.dmPosition.y + LONG(m.dmPelsHeight))};
    return true;
  }
  return false;
}

bool vd_install(HWND owner, DWORD* code) { return run_elevated(L"install", owner, code); }

bool vd_plug(bool on, bool mayAsk, HWND owner) {
  if (run_task(on ? kTaskOn : kTaskOff) && wait_screen(on, 6000)) return true;
  if (!mayAsk) return false;
  DWORD code = 0;
  if (!run_elevated(on ? L"on" : L"off", owner, &code)) return false;
  return wait_screen(on, 6000);
}

void vd_extend_desktop() {
  typedef LONG(WINAPI * SetConfig)(UINT32, void*, UINT32, void*, UINT32);
  HMODULE u = GetModuleHandleW(L"user32.dll");
  auto set = u ? reinterpret_cast<SetConfig>(reinterpret_cast<void*>(GetProcAddress(u, "SetDisplayConfig"))) : nullptr;
  if (set) set(0, nullptr, 0, nullptr, 0x80 /* SDC_APPLY */ | 0x04 /* SDC_TOPOLOGY_EXTEND */);
  Sleep(600);
  std::wstring dev = screen_device();
  if (dev.empty()) return;
  DEVMODEW m{};
  m.dmSize = sizeof m;
  if (!EnumDisplaySettingsW(dev.c_str(), ENUM_CURRENT_SETTINGS, &m)) return;
  if (m.dmPelsWidth == 1920 && m.dmPelsHeight == 1080) {  // the driver's default is small to read on a phone
    m.dmPelsWidth = 1360;
    m.dmPelsHeight = 768;
  }
  // diagonally below the main screen (the two touch only at a corner): the PC's own mouse does not wander onto it
  m.dmPosition.x = GetSystemMetrics(SM_CXSCREEN);
  m.dmPosition.y = GetSystemMetrics(SM_CYSCREEN);
  m.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_POSITION;
  ChangeDisplaySettingsExW(dev.c_str(), &m, nullptr, CDS_UPDATEREGISTRY | CDS_NORESET, nullptr);
  ChangeDisplaySettingsExW(nullptr, nullptr, nullptr, 0, nullptr);
}

}  // namespace dk
