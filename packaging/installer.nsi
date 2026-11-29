Unicode true
Target amd64-unicode
!include "MUI2.nsh"
!include "x64.nsh"
!define VERSION "0.1.2"
!ifndef APP_EXE
!define APP_EXE "..\build-win\CapPlayer.exe"
!endif
!ifndef DIST
!define DIST "..\dist"
!endif
Name "CapPlayer"
OutFile "${DIST}\CapPlayer-${VERSION}-x64-setup.exe"
InstallDir "$LOCALAPPDATA\Programs\CapPlayer"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Icon capplayer.ico
UninstallIcon capplayer.ico
VIProductVersion "0.1.2.0"
VIAddVersionKey "ProductName" "CapPlayer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "CapPlayer 采集卡播放器安装程序"
VIAddVersionKey "LegalCopyright" "CapPlayer contributors"
!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"
Function .onInit
  ${IfNot} ${RunningX64}
    MessageBox MB_ICONSTOP "需要 64 位 Windows。"
    Abort
  ${EndIf}
FunctionEnd
Section
  SetRegView 64
  SetShellVarContext current
  SetOutPath "$INSTDIR"
  File /oname=CapPlayer.exe "${APP_EXE}"
  File "..\README.md"
  SetOutPath "$INSTDIR\docs"
  File "..\docs\DELIVERY.md"
  File "..\docs\ACCEPTANCE.md"
  File "..\docs\VIDEO.md"
  File "..\docs\VENDORS.md"
  SetOutPath "$INSTDIR\docs\synthetic"
  File "..\docs\synthetic\*.png"
  File "..\docs\synthetic\*.csv"
  File "..\docs\synthetic\*.json"
  SetOutPath "$INSTDIR\notices"
  File "..\notices\*.txt"
  SetOutPath "$INSTDIR"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\CapPlayer.lnk" "$INSTDIR\CapPlayer.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "DisplayName" "CapPlayer 采集卡播放器"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "DisplayIcon" "$INSTDIR\CapPlayer.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer" "NoRepair" 1
SectionEnd
Section "Uninstall"
  SetShellVarContext current
  SetRegView 64
  Delete "$SMPROGRAMS\CapPlayer.lnk"
  Delete "$INSTDIR\CapPlayer.exe"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\docs\DELIVERY.md"
  Delete "$INSTDIR\docs\VIDEO.md"
  Delete "$INSTDIR\docs\VENDORS.md"
  Delete "$INSTDIR\docs\ACCEPTANCE.md"
  ; Delete only shipped files. Do not recurse or delete user recordings.
  !include "remove-assets.nsh"
  RMDir "$INSTDIR\docs\synthetic"
  RMDir "$INSTDIR\docs"
  RMDir "$INSTDIR\notices"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer"
  DeleteRegKey HKCU "Software\CapPlayer"
SectionEnd
