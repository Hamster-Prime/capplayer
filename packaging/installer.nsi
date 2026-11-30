Unicode true
Target amd64-unicode
!include "MUI2.nsh"
!include "x64.nsh"
!define VERSION "0.1.4"
!ifndef APP_EXE
!define APP_EXE "..\build-win\CapPlayer.exe"
!endif
!ifndef DIST
!define DIST "..\dist"
!endif
Name "CapPlayer"
!ifdef RIFE_STAGE
OutFile "${DIST}\CapPlayer-${VERSION}-x64-rife-setup.exe"
!else
OutFile "${DIST}\CapPlayer-${VERSION}-x64-setup.exe"
!endif
InstallDir "$LOCALAPPDATA\Programs\CapPlayer"
RequestExecutionLevel user
SetCompressor /SOLID lzma
Icon capplayer.ico
UninstallIcon capplayer.ico
VIProductVersion "0.1.4.0"
VIAddVersionKey "ProductName" "CapPlayer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "CapPlayer 采集卡播放器安装程序"
VIAddVersionKey "LegalCopyright" "CapPlayer contributors"
!define MUI_ABORTWARNING
!ifdef RIFE_STAGE
!insertmacro MUI_PAGE_LICENSE "${RIFE_STAGE}\notices\DirectML-LICENSE.txt"
!endif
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
!define RIFE_DIR "$INSTDIR\runtime\rife-bundled"
!define RIFE_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\CapPlayer"

; The install and uninstall manifests must match. Never use File /r or
; RMDir /r here: neither runtime\rife nor user files belong to the installer.
!macro RifeFiles action
  !insertmacro ${action} "" "onnxruntime.dll"
  !insertmacro ${action} "" "onnxruntime_providers_shared.dll"
  !insertmacro ${action} "" "DirectML.dll"
  !insertmacro ${action} "" "rife_v4.26.onnx"
  !insertmacro ${action} "\notices" "ORT-LICENSE.txt"
  !insertmacro ${action} "\notices" "ORT-ThirdPartyNotices.txt"
  !insertmacro ${action} "\notices" "ORT-Privacy.md"
  !insertmacro ${action} "\notices" "DirectML-LICENSE.txt"
  !insertmacro ${action} "\notices" "DirectML-LICENSE-CODE.txt"
  !insertmacro ${action} "\notices" "DirectML-ThirdPartyNotices.txt"
!macroend

!macro InstallRifeFile sub file
  SetOutPath "${RIFE_DIR}${sub}"
  File "${RIFE_STAGE}${sub}\${file}"
!macroend
!macro RemoveRifeFile sub file
  ${If} ${FileExists} "${RIFE_DIR}${sub}\${file}"
    ClearErrors
    Delete "${RIFE_DIR}${sub}\${file}"
    ${If} ${Errors}
      MessageBox MB_ICONSTOP "无法移除 ${file}。请退出播放器后重试。" /SD IDOK
      SetErrorLevel 1
      Abort
    ${EndIf}
  ${EndIf}
!macroend

!macro RefuseRifeRedirect path
  System::Call 'kernel32::GetFileAttributesW(w "${path}") i.r1'
  ${If} $1 != -1
    IntOp $1 $1 & 0x400  ; FILE_ATTRIBUTE_REPARSE_POINT
    ${If} $1 != 0
      MessageBox MB_ICONSTOP "运行时目录有路径重定向，取消操作：${path}" /SD IDOK
      SetErrorLevel 1
      Abort
    ${EndIf}
  ${EndIf}
!macroend
!macro CheckRifeDirs
  !insertmacro RefuseRifeRedirect "$INSTDIR\runtime"
  !insertmacro RefuseRifeRedirect "${RIFE_DIR}"
  !insertmacro RefuseRifeRedirect "${RIFE_DIR}\notices"
!macroend

!macro RemoveOwnedRife
  ReadRegStr $0 HKCU "${RIFE_KEY}" "RifeBundlePath"
  ${If} $0 == "${RIFE_DIR}"
    !insertmacro CheckRifeDirs
    !insertmacro RifeFiles RemoveRifeFile
    RMDir "${RIFE_DIR}\notices"
    RMDir "${RIFE_DIR}"
    RMDir "$INSTDIR\runtime"
    DeleteRegValue HKCU "${RIFE_KEY}" "RifeBundlePath"
  ${EndIf}
!macroend

Section
  SetRegView 64
  SetShellVarContext current
!ifdef RIFE_STAGE
  !insertmacro CheckRifeDirs
  ReadRegStr $0 HKCU "${RIFE_KEY}" "RifeBundlePath"
  ${If} $0 != "${RIFE_DIR}"
    System::Call 'kernel32::GetFileAttributesW(w "${RIFE_DIR}") i.r1'
    ${If} $1 != -1
      MessageBox MB_ICONSTOP "已存在非安装程序管理的 rife-bundled 路径。请手动移开后重试；不会覆盖其中内容。" /SD IDOK
      SetErrorLevel 1
      Abort
    ${EndIf}
  ${EndIf}
!else
  ; Reinstalling the slim player removes only its previously bundled files.
  !insertmacro RemoveOwnedRife
!endif
  SetOutPath "$INSTDIR"
  File /oname=CapPlayer.exe "${APP_EXE}"
  File "..\README.md"
  SetOutPath "$INSTDIR\docs"
  File "..\docs\DELIVERY.md"
  File "..\docs\ACCEPTANCE.md"
  File "..\docs\VIDEO.md"
  File "..\docs\VENDORS.md"
  File "..\docs\RIFE.md"
  SetOutPath "$INSTDIR\tools"
  File "..\tools\install_rife.py"
  SetOutPath "$INSTDIR\docs\synthetic"
  File "..\docs\synthetic\*.png"
  File "..\docs\synthetic\*.csv"
  File "..\docs\synthetic\*.json"
  SetOutPath "$INSTDIR\notices"
  File "..\notices\*.txt"
!ifdef RIFE_STAGE
  ; Register ownership before extraction so an interrupted copy is repairable.
  WriteRegStr HKCU "${RIFE_KEY}" "RifeBundlePath" "${RIFE_DIR}"
  !insertmacro RifeFiles InstallRifeFile
!endif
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
  !insertmacro RemoveOwnedRife
  Delete "$SMPROGRAMS\CapPlayer.lnk"
  Delete "$INSTDIR\CapPlayer.exe"
  Delete "$INSTDIR\README.md"
  Delete "$INSTDIR\Uninstall.exe"
  Delete "$INSTDIR\docs\DELIVERY.md"
  Delete "$INSTDIR\docs\VIDEO.md"
  Delete "$INSTDIR\docs\VENDORS.md"
  Delete "$INSTDIR\docs\RIFE.md"
  Delete "$INSTDIR\tools\install_rife.py"
  RMDir "$INSTDIR\tools"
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
