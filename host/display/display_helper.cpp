// LocalDeskDisplay(64).exe - the built-in virtual second screen of LocalDesk Host.
//   install <driver folder> | remove | on | off | status | tasks
// The driver itself is Amyuni's "USB Mobile Monitor Virtual Display" (usbmmidd), shipped unmodified with its license and
// signed by Microsoft; this program only installs it (documented SetupAPI calls) and asks it to plug a monitor in or out.
// Needs administrator rights (except "status"). A 64-bit Windows needs the 64-bit build. Log: %TEMP%\LocalDeskDisplay.log
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#include <newdev.h>
#include <shellapi.h>

#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "../src/virtual_display_ids.h"

static void log_line(const wchar_t* fmt, ...) {
  wchar_t temp[MAX_PATH] = L"";
  GetTempPathW(MAX_PATH, temp);
  std::wstring path = std::wstring(temp) + L"LocalDeskDisplay.log";
  FILE* f = _wfopen(path.c_str(), L"ab");
  if (!f) return;
  wchar_t text[1024];
  va_list ap;
  va_start(ap, fmt);
  _vsnwprintf(text, 1023, fmt, ap);
  va_end(ap);
  text[1023] = 0;
  char utf8[3072];
  int n = WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8, sizeof utf8, nullptr, nullptr);
  SYSTEMTIME t;
  GetLocalTime(&t);
  std::fprintf(f, "%02d:%02d:%02d %.*s\r\n", t.wHour, t.wMinute, t.wSecond, n > 0 ? n - 1 : 0, utf8);
  std::fclose(f);
}

static bool has_hardware_id(HDEVINFO set, SP_DEVINFO_DATA& d) {
  wchar_t ids[1024] = L"";
  if (!SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, nullptr, reinterpret_cast<BYTE*>(ids), sizeof ids - 4, nullptr)) return false;
  for (const wchar_t* p = ids; *p; p += wcslen(p) + 1)
    if (_wcsicmp(p, dk::kDisplayHardwareId) == 0) return true;
  return false;
}

// every device node of our driver (also ones that are not present); `remove` takes them out
static int devices(bool remove) {
  HDEVINFO set = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES);
  if (set == INVALID_HANDLE_VALUE) return 0;
  int found = 0;
  SP_DEVINFO_DATA d{};
  d.cbSize = sizeof d;
  for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); i++) {
    if (!has_hardware_id(set, d)) continue;
    found++;
    if (remove && !SetupDiCallClassInstaller(DIF_REMOVE, set, &d)) log_line(L"remove failed: %lu", GetLastError());
  }
  SetupDiDestroyDeviceInfoList(set);
  return found;
}

static DWORD install(const std::wstring& folder) {
  std::wstring inf = folder + L"\\usbmmIdd.inf";
  wchar_t full[MAX_PATH * 2] = L"";
  if (!GetFullPathNameW(inf.c_str(), MAX_PATH * 2, full, nullptr) || GetFileAttributesW(full) == INVALID_FILE_ATTRIBUTES) {
    log_line(L"no INF at %ls", inf.c_str());
    return ERROR_FILE_NOT_FOUND;
  }
  GUID cls{};
  wchar_t className[64] = L"";
  if (!SetupDiGetINFClassW(full, &cls, className, 64, nullptr)) return GetLastError();
  bool created = false;
  if (devices(false) == 0) {  // a "root" device that the driver will run on
    HDEVINFO set = SetupDiCreateDeviceInfoList(&cls, nullptr);
    if (set == INVALID_HANDLE_VALUE) return GetLastError();
    SP_DEVINFO_DATA d{};
    d.cbSize = sizeof d;
    static const wchar_t ids[] = L"usbmmidd\0";  // a list: ends with two zeros
    DWORD err = 0;
    if (!SetupDiCreateDeviceInfoW(set, className, &cls, nullptr, nullptr, DICD_GENERATE_ID, &d) ||
        !SetupDiSetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, reinterpret_cast<const BYTE*>(ids), sizeof ids) ||
        !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &d))
      err = GetLastError();
    SetupDiDestroyDeviceInfoList(set);
    if (err) {
      log_line(L"creating the device failed: 0x%08lx", err);
      return err;
    }
    created = true;
  }
  BOOL reboot = FALSE;
  if (!UpdateDriverForPlugAndPlayDevicesW(nullptr, dk::kDisplayHardwareId, full, INSTALLFLAG_FORCE, &reboot)) {
    DWORD err = GetLastError();
    log_line(L"installing the driver failed: 0x%08lx", err);
    if (created) devices(true);  // leave nothing half done
    return err ? err : ERROR_INSTALL_FAILURE;
  }
  log_line(L"driver installed%ls", reboot ? L" (Windows asks for a restart)" : L"");
  return 0;
}

static bool interface_path(std::wstring* out) {
  HDEVINFO set = SetupDiGetClassDevsW(&dk::kDisplayInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
  if (set == INVALID_HANDLE_VALUE) return false;
  SP_DEVICE_INTERFACE_DATA i{};
  i.cbSize = sizeof i;
  bool ok = false;
  if (SetupDiEnumDeviceInterfaces(set, nullptr, &dk::kDisplayInterface, 0, &i)) {
    DWORD need = 0;
    SetupDiGetDeviceInterfaceDetailW(set, &i, nullptr, 0, &need, nullptr);
    if (need >= sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) {
      std::vector<BYTE> buf(need + 4);
      auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buf.data());
      detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
      if (SetupDiGetDeviceInterfaceDetailW(set, &i, detail, need, nullptr, nullptr)) {
        *out = detail->DevicePath;
        ok = true;
      }
    }
  }
  SetupDiDestroyDeviceInfoList(set);
  return ok;
}

static DWORD plug(bool add) {
  std::wstring path;
  for (int i = 0; i < 40 && !interface_path(&path); i++) Sleep(150);  // right after installing it takes a moment
  if (path.empty()) {
    log_line(L"the driver is not installed or not running");
    return ERROR_NOT_FOUND;
  }
  HANDLE h = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
  if (h == INVALID_HANDLE_VALUE) {
    DWORD e = GetLastError();
    log_line(L"cannot open the driver: %lu", e);
    return e;
  }
  BYTE cmd[4] = {BYTE(add ? 0x10 : 0x00), 0, 0, 0};
  DWORD got = 0;
  DWORD err = DeviceIoControl(h, dk::kDisplayPlugCode, cmd, sizeof cmd, nullptr, 0, &got, nullptr) ? 0 : GetLastError();
  CloseHandle(h);
  log_line(L"screen %ls: %lu", add ? L"on" : L"off", err);
  return err;
}

// ------------------------------------------------------------------ run "on" / "off" later without asking for permission
static DWORD run_wait(const std::wstring& cmd) {
  std::vector<wchar_t> c(cmd.begin(), cmd.end());
  c.push_back(0);
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  if (!CreateProcessW(nullptr, c.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return GetLastError();
  DWORD code = 1;
  WaitForSingleObject(pi.hProcess, 15000);
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hProcess);
  CloseHandle(pi.hThread);
  return code;
}

static std::wstring xml_text(const std::wstring& s) {
  std::wstring o;
  for (wchar_t c : s) {
    if (c == L'&') o += L"&amp;";
    else if (c == L'<') o += L"&lt;";
    else if (c == L'>') o += L"&gt;";
    else o += c;
  }
  return o;
}

// An on-demand task of this user with the highest rights: the (normal) Host can start it without a permission window.
static DWORD make_task(const wchar_t* name, const wchar_t* argument) {
  wchar_t exe[MAX_PATH * 2] = L"", domain[256] = L"", user[256] = L"", temp[MAX_PATH] = L"";
  GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
  GetEnvironmentVariableW(L"USERDOMAIN", domain, 256);
  GetEnvironmentVariableW(L"USERNAME", user, 256);
  GetTempPathW(MAX_PATH, temp);
  std::wstring xml =
      L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\r\n"
      L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\r\n"
      L"  <RegistrationInfo><Description>LocalDesk virtual second screen</Description></RegistrationInfo>\r\n"
      L"  <Triggers />\r\n"
      L"  <Principals><Principal id=\"Author\"><UserId>" + xml_text(std::wstring(domain) + L"\\" + user) +
      L"</UserId><LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>\r\n"
      L"  <Settings><MultipleInstancesPolicy>Queue</MultipleInstancesPolicy><DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>"
      L"<StopIfGoingOnBatteries>false</StopIfGoingOnBatteries><AllowStartOnDemand>true</AllowStartOnDemand><ExecutionTimeLimit>PT1M</ExecutionTimeLimit></Settings>\r\n"
      L"  <Actions Context=\"Author\"><Exec><Command>" + xml_text(exe) + L"</Command><Arguments>" + argument + L"</Arguments></Exec></Actions>\r\n"
      L"</Task>\r\n";
  std::wstring file = std::wstring(temp) + L"LocalDeskTask.xml";
  FILE* f = _wfopen(file.c_str(), L"wb");
  if (!f) return ERROR_WRITE_FAULT;
  const unsigned char bom[2] = {0xFF, 0xFE};
  std::fwrite(bom, 1, 2, f);
  std::fwrite(xml.data(), sizeof(wchar_t), xml.size(), f);
  std::fclose(f);
  DWORD code = run_wait(std::wstring(L"schtasks.exe /Create /F /TN \"") + name + L"\" /XML \"" + file + L"\"");
  DeleteFileW(file.c_str());
  log_line(L"task %ls: %lu", name, code);
  return code;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
  int argc = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
  std::wstring cmd = argc > 1 ? argv[1] : L"";
  if (cmd == L"status") {
    std::wstring p;
    return interface_path(&p) ? 0 : 1;
  }
  if (cmd == L"install") {
    wchar_t exe[MAX_PATH * 2] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH * 2);
    std::wstring dir = exe;
    dir = dir.substr(0, dir.find_last_of(L'\\'));
    DWORD r = install(argc > 2 ? std::wstring(argv[2]) : dir + L"\\driver");
    if (r == 0) {
      make_task(dk::kTaskOn, L"on");
      make_task(dk::kTaskOff, L"off");
    }
    return int(r);
  }
  if (cmd == L"on") return int(plug(true));
  if (cmd == L"off") return int(plug(false));
  if (cmd == L"tasks") return int(make_task(dk::kTaskOn, L"on") | make_task(dk::kTaskOff, L"off"));
  if (cmd == L"remove") {
    std::wstring p;
    if (interface_path(&p)) plug(false);
    run_wait(std::wstring(L"schtasks.exe /Delete /F /TN \"") + dk::kTaskOn + L"\"");
    run_wait(std::wstring(L"schtasks.exe /Delete /F /TN \"") + dk::kTaskOff + L"\"");
    log_line(L"removing %d device(s)", devices(false));
    devices(true);
    return 0;
  }
  return ERROR_INVALID_PARAMETER;
}
