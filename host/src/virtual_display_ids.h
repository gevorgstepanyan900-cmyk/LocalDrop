// Names and numbers of the built-in virtual second screen (Amyuni usbmmidd), shared by LocalDesk Host and its helper.
#pragma once
#include <windows.h>

namespace dk {

constexpr const wchar_t* kDisplayHardwareId = L"usbmmidd";
constexpr const wchar_t* kDisplayName = L"USB Mobile Monitor";  // start of the screen's device name in Windows
// the driver's control interface {b5ffd75f-da40-4353-8ff8-b6daf6f1d8ca} and its "plug a monitor in / out" request
static const GUID kDisplayInterface = {0xb5ffd75f, 0xda40, 0x4353, {0x8f, 0xf8, 0xb6, 0xda, 0xf6, 0xf1, 0xd8, 0xca}};
constexpr DWORD kDisplayPlugCode = 2307084;
constexpr const wchar_t* kTaskOn = L"LocalDesk Display On";
constexpr const wchar_t* kTaskOff = L"LocalDesk Display Off";

}  // namespace dk
