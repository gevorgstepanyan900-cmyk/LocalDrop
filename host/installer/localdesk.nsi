; LocalDesk Host installer (NSIS 3).  makensis -DVERSION=1.0.0 -DEXE_PATH=path\to\LocalDeskHost.exe localdesk.nsi
Unicode true
!ifndef VERSION
  !define VERSION "1.0.0"
!endif
!ifndef EXE_PATH
  !define EXE_PATH "LocalDeskHost.exe"
!endif
!define APP "LocalDesk Host"
!define EXE "LocalDeskHost.exe"
!define RULE "LocalDeskHost"
!define TASK "LocalDesk"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\LocalDeskHost"

Name "${APP} ${VERSION}"
OutFile "LocalDesk-Host-Setup-${VERSION}.exe"
InstallDir "$PROGRAMFILES\LocalDesk"
InstallDirRegKey HKLM "Software\LocalDesk" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails nevershow
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "LocalDesk"

!include "MUI2.nsh"
!include "x64.nsh"
!include "WinVer.nsh"
!ifndef BUILD_DIR
  !define BUILD_DIR "."
!endif
!define MUI_ICON "..\res\host.ico"
!define MUI_UNICON "..\res\host.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN
!define MUI_FINISHPAGE_RUN_FUNCTION LaunchAsUser
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Armenian"
!insertmacro MUI_LANGUAGE "Russian"

LangString SEC_MAIN ${LANG_ENGLISH} "LocalDesk Host (required)"
LangString SEC_MAIN ${LANG_ARMENIAN} "LocalDesk Host (պարտադիր)"
LangString SEC_MAIN ${LANG_RUSSIAN} "LocalDesk Host (обязательно)"
LangString SEC_DESKTOP ${LANG_ENGLISH} "Desktop shortcut"
LangString SEC_DESKTOP ${LANG_ARMENIAN} "Դյուրանցում աշխատասեղանին"
LangString SEC_DESKTOP ${LANG_RUSSIAN} "Ярлык на рабочем столе"
LangString SEC_AUTO ${LANG_ENGLISH} "Start with Windows (as administrator: all programs can be controlled)"
LangString SEC_AUTO ${LANG_ARMENIAN} "Գործարկել Windows-ի հետ (ադմինիստրատորի իրավունքներով. բոլոր ծրագրերը կառավարվում են)"
LangString SEC_AUTO ${LANG_RUSSIAN} "Запускать с Windows (от администратора: можно управлять всеми программами)"

LangString SEC_DISPLAY ${LANG_ENGLISH} "Built-in second screen for the phone (virtual monitor, Windows 10/11)"
LangString SEC_DISPLAY ${LANG_ARMENIAN} "Ներդրված երկրորդ էկրան հեռախոսի համար (վիրտուալ մոնիտոր, Windows 10/11)"
LangString SEC_DISPLAY ${LANG_RUSSIAN} "Встроенный второй экран для телефона (виртуальный монитор, Windows 10/11)"

; the helper that installs / removes the virtual screen: a 64-bit Windows needs the 64-bit one
!macro DisplayHelper ARGS
  ${If} ${RunningX64}
    ExecWait '"$INSTDIR\LocalDeskDisplay64.exe" ${ARGS}' $1
  ${Else}
    ExecWait '"$INSTDIR\LocalDeskDisplay.exe" ${ARGS}' $1
  ${EndIf}
!macroend

; close a running copy first
!macro CloseRunning
  FindWindow $0 "LocalDeskHostWindow"
  IntCmp $0 0 +3
    SendMessage $0 ${WM_CLOSE} 0 0
    Sleep 800
  nsExec::Exec 'taskkill /F /IM ${EXE}'
!macroend

; "Run now" without administrator rights would need the shell: start through explorer
Function LaunchAsUser
  Exec '"$WINDIR\explorer.exe" "$INSTDIR\${EXE}"'
FunctionEnd

Section "$(SEC_MAIN)" SecMain
  SectionIn RO
  !insertmacro CloseRunning
  SetOutPath "$INSTDIR"
  File "${EXE_PATH}"
  ; the virtual second screen: Amyuni's driver exactly as published (signed by Microsoft) with its license, and our helper
  File "${BUILD_DIR}\LocalDeskDisplay.exe"
  File "${BUILD_DIR}\LocalDeskDisplay64.exe"
  SetOutPath "$INSTDIR\driver"
  File "..\..\third_party\usbmmidd\usbmmIdd.inf"
  File "..\..\third_party\usbmmidd\usbmmidd.cat"
  File "..\..\third_party\usbmmidd\License.txt"
  File "..\..\third_party\usbmmidd\idd_instructions.txt"
  SetOutPath "$INSTDIR\driver\x64"
  File "..\..\third_party\usbmmidd\x64\usbmmIdd.dll"
  SetOutPath "$INSTDIR\driver\Win32"
  File "..\..\third_party\usbmmidd\Win32\usbmmIdd.dll"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\LocalDesk" "InstallDir" "$INSTDIR"
  CreateDirectory "$SMPROGRAMS\LocalDesk"
  CreateShortcut "$SMPROGRAMS\LocalDesk\LocalDesk Host.lnk" "$INSTDIR\${EXE}"
  CreateShortcut "$SMPROGRAMS\LocalDesk\Uninstall LocalDesk Host.lnk" "$INSTDIR\Uninstall.exe"
  ; Windows Firewall: all network types (a phone hotspot is often "Public"). The program still asks for the PIN.
  nsExec::Exec 'netsh advfirewall firewall delete rule name=all program="$INSTDIR\${EXE}"'
  nsExec::Exec 'netsh advfirewall firewall delete rule name=${RULE}'
  nsExec::Exec 'netsh advfirewall firewall add rule name=${RULE} dir=in action=allow program="$INSTDIR\${EXE}" enable=yes profile=any'
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "LocalDesk"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" 700
SectionEnd

Section "$(SEC_DISPLAY)" SecDisplay
  ${If} ${AtLeastWin10}
    !insertmacro DisplayHelper "install"
    ${If} $1 <> 0
      DetailPrint "second screen: code $1 (see LocalDeskDisplay.log in the TEMP folder); the button in LocalDesk Host tries again"
    ${EndIf}
  ${EndIf}
SectionEnd

Section "$(SEC_DESKTOP)" SecDesktop
  CreateShortcut "$DESKTOP\LocalDesk Host.lnk" "$INSTDIR\${EXE}"
SectionEnd

Section /o "$(SEC_AUTO)" SecAuto
  nsExec::Exec 'schtasks.exe /Create /F /TN ${TASK} /SC ONLOGON /RL HIGHEST /TR "\"$INSTDIR\${EXE}\" --tray"'
SectionEnd

Section "Uninstall"
  !insertmacro CloseRunning
  !insertmacro DisplayHelper "remove"
  Delete "$INSTDIR\LocalDeskDisplay.exe"
  Delete "$INSTDIR\LocalDeskDisplay64.exe"
  RMDir /r "$INSTDIR\driver"
  nsExec::Exec 'netsh advfirewall firewall delete rule name=${RULE}'
  nsExec::Exec 'schtasks.exe /Delete /F /TN ${TASK}'
  DeleteRegValue HKCU "Software\Microsoft\Windows\CurrentVersion\Run" "LocalDesk"
  Delete "$INSTDIR\${EXE}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\LocalDesk\LocalDesk Host.lnk"
  Delete "$SMPROGRAMS\LocalDesk\Uninstall LocalDesk Host.lnk"
  RMDir "$SMPROGRAMS\LocalDesk"
  Delete "$DESKTOP\LocalDesk Host.lnk"
  DeleteRegKey HKLM "${UNINST_KEY}"
  DeleteRegKey HKLM "Software\LocalDesk"
  ; %APPDATA%\LocalDesk (PIN, remembered phones) stays
SectionEnd
