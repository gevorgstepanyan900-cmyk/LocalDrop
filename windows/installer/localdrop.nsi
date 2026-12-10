; LocalDrop installer (NSIS 3). Build:  makensis -DVERSION=1.0.0 -DEXE_PATH=path\to\LocalDrop.exe localdrop.nsi
Unicode true
!ifndef VERSION
  !define VERSION "1.0.0"
!endif
!ifndef EXE_PATH
  !define EXE_PATH "LocalDrop.exe"
!endif
!define APP "LocalDrop"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP}"

Name "${APP} ${VERSION}"
OutFile "${APP}-Setup-${VERSION}.exe"
InstallDir "$PROGRAMFILES\${APP}"
InstallDirRegKey HKLM "Software\${APP}" "InstallDir"
RequestExecutionLevel admin
SetCompressor /SOLID lzma
ShowInstDetails nevershow
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${APP}"
VIAddVersionKey "FileDescription" "${APP} installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "LocalDrop"

!include "MUI2.nsh"
!define MUI_ICON "..\res\app.ico"
!define MUI_UNICON "..\res\app.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP}.exe"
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

; texts of the components page (NSIS translates the wizard itself)
LangString SEC_MAIN ${LANG_ENGLISH} "LocalDrop (required)"
LangString SEC_MAIN ${LANG_ARMENIAN} "LocalDrop (պարտադիր)"
LangString SEC_MAIN ${LANG_RUSSIAN} "LocalDrop (обязательно)"
LangString SEC_START ${LANG_ENGLISH} "Start menu shortcut"
LangString SEC_START ${LANG_ARMENIAN} "Դյուրանցում Start ցանկում"
LangString SEC_START ${LANG_RUSSIAN} "Ярлык в меню «Пуск»"
LangString SEC_DESKTOP ${LANG_ENGLISH} "Desktop shortcut"
LangString SEC_DESKTOP ${LANG_ARMENIAN} "Դյուրանցում աշխատասեղանին"
LangString SEC_DESKTOP ${LANG_RUSSIAN} "Ярлык на рабочем столе"

; Close a running copy first (the program has a single window class)
!macro CloseRunning
  FindWindow $0 "LocalDropWindow"
  IntCmp $0 0 +3
    SendMessage $0 ${WM_CLOSE} 0 0
    Sleep 800
!macroend

Section "$(SEC_MAIN)" SecMain
  SectionIn RO
  !insertmacro CloseRunning
  SetOutPath "$INSTDIR"
  File "${EXE_PATH}"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "Software\${APP}" "InstallDir" "$INSTDIR"

  ; Windows Firewall: ALL network types. A phone hotspot or a new Wi-Fi is often classed as "Public", and a rule for
  ; private networks only would silently block the phone. (The program only accepts a transfer after the user says yes.)
  nsExec::Exec 'netsh advfirewall firewall delete rule name="${APP}"'
  nsExec::Exec 'netsh advfirewall firewall add rule name="${APP}" dir=in action=allow program="$INSTDIR\${APP}.exe" enable=yes profile=any'

  ; Apps & features / Programs and Features
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${APP}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\${APP}.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "${APP}"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" 1500
SectionEnd

Section "$(SEC_START)" SecStart
  CreateDirectory "$SMPROGRAMS\${APP}"
  CreateShortcut "$SMPROGRAMS\${APP}\${APP}.lnk" "$INSTDIR\${APP}.exe"
  CreateShortcut "$SMPROGRAMS\${APP}\Uninstall ${APP}.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "$(SEC_DESKTOP)" SecDesktop
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\${APP}.exe"
SectionEnd

Section "Uninstall"
  FindWindow $0 "LocalDropWindow"
  IntCmp $0 0 +3
    SendMessage $0 ${WM_CLOSE} 0 0
    Sleep 800
  nsExec::Exec 'netsh advfirewall firewall delete rule name="${APP}"'
  Delete "$INSTDIR\${APP}.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\${APP}\${APP}.lnk"
  Delete "$SMPROGRAMS\${APP}\Uninstall ${APP}.lnk"
  RMDir "$SMPROGRAMS\${APP}"
  Delete "$DESKTOP\${APP}.lnk"
  DeleteRegKey HKLM "${UNINST_KEY}"
  DeleteRegKey HKLM "Software\${APP}"
  ; the user's settings (%APPDATA%\LocalDrop) and received files are left untouched
SectionEnd
