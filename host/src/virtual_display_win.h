// The built-in virtual second screen, seen from LocalDesk Host (no administrator rights needed for the checks).
#pragma once
#include <windows.h>

namespace dk {

bool vd_windows_supported();          // Windows 10 or newer
bool vd_installed();                  // the driver is there and running
bool vd_screen_present();             // the virtual screen is plugged in
bool vd_screen_area(RECT* r);         // where it is on the desktop
bool vd_install(HWND owner, DWORD* code);  // asks for administrator permission
// plugs the virtual screen in / out: through the helper's scheduled task (no window); if that is not possible and `mayAsk`,
// through the helper with a permission window. Waits until Windows has noticed.
bool vd_plug(bool on, bool mayAsk, HWND owner);
void vd_extend_desktop();             // Windows "Extend", and a resolution that reads well on a phone

}  // namespace dk
