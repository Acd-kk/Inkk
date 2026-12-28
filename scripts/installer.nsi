Unicode true
RequestExecutionLevel user
ManifestDPIAware true
SetCompressor /SOLID lzma
SetCompressorDictSize 32
SetDatablockOptimize on
SetOverwrite on
!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"
!include "x64.nsh"

!define AppKey "Software\Microsoft\Windows\CurrentVersion\Uninstall\Inkk.User"
!define AppHome "$LOCALAPPDATA\Programs\Inkk"
!define MUI_ICON "${ICONFILE}"
!define MUI_UNICON "${ICONFILE}"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\Inkk.exe"
!define MUI_FINISHPAGE_RUN_NOTCHECKED
Name "Inkk"
OutFile "${SETUPFILE}"
InstallDir "${AppHome}"
BrandingText "Inkk   ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "Inkk"
VIAddVersionKey "FileDescription" "Inkk Markdown Editor Setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "Inkk"
ShowInstDetails nevershow
ShowUninstDetails nevershow
Var Portable

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "TradChinese"
!insertmacro MUI_LANGUAGE "Japanese"
!insertmacro MUI_LANGUAGE "Korean"

LangString AppInfo ${LANG_ENGLISH} "Inkk Markdown editor for your account. The installer leaves file associations unchanged."
LangString AppInfo ${LANG_SIMPCHINESE} "为当前用户安装 Inkk Markdown 编辑器，保留现有文件关联。"
LangString AppInfo ${LANG_TRADCHINESE} "為目前使用者安裝 Inkk Markdown 編輯器，保留現有檔案關聯。"
LangString AppInfo ${LANG_JAPANESE} "現在のユーザー用に Inkk をインストールします。ファイルの関連付けは変更しません。"
LangString AppInfo ${LANG_KOREAN} "현재 사용자를 위해 Inkk를 설치합니다. 기존 파일 연결은 변경되지 않습니다."
LangString Shortcut ${LANG_ENGLISH} "Desktop shortcut"
LangString Shortcut ${LANG_SIMPCHINESE} "创建桌面快捷方式"
LangString Shortcut ${LANG_TRADCHINESE} "建立桌面捷徑"
LangString Shortcut ${LANG_JAPANESE} "デスクトップのショートカット"
LangString Shortcut ${LANG_KOREAN} "바탕 화면 바로 가기"
LangString Busy ${LANG_ENGLISH} "Close Inkk, including its tray icon, and try again."
LangString Busy ${LANG_SIMPCHINESE} "请先退出所有 Inkk 窗口及托盘程序，再重试。"
LangString Busy ${LANG_TRADCHINESE} "請先退出所有 Inkk 視窗和系統匣程式，再重試。"
LangString Busy ${LANG_JAPANESE} "タスクトレイを含むすべての Inkk を終了して再試行してください。"
LangString Busy ${LANG_KOREAN} "트레이 아이콘을 포함하여 Inkk를 종료하고 다시 시도하세요."
LangString Unsafe ${LANG_ENGLISH} "The destination is already in use or does not belong to this installation.$\r$\n$INSTDIR"
LangString Unsafe ${LANG_SIMPCHINESE} "目标位置正在使用或不属于本次安装。$\r$\n$INSTDIR"
LangString Unsafe ${LANG_TRADCHINESE} "目標位置正在使用或不屬於本次安裝。$\r$\n$INSTDIR"
LangString Unsafe ${LANG_JAPANESE} "この場所は使用中か、インストール先として認識できません。$\r$\n$INSTDIR"
LangString Unsafe ${LANG_KOREAN} "대상 위치가 사용 중이거나 이 설치에 속해 있지 않습니다.$\r$\n$INSTDIR"

!macro CheckAvailable
    ${If} ${FileExists} "$INSTDIR\Inkk.exe"
        ClearErrors
        FileOpen $0 "$INSTDIR\Inkk.exe" a
        ${If} ${Errors}
            MessageBox MB_ICONSTOP|MB_OK "$(Busy)" /SD IDOK
            SetErrorLevel 2
            Abort
        ${EndIf}
        FileClose $0
    ${EndIf}
!macroend

Function .onInit
    ${IfNot} ${RunningX64}
        MessageBox MB_OK|MB_ICONSTOP "Inkk requires 64-bit Windows." /SD IDOK
        SetErrorLevel 2
        Abort
    ${EndIf}
    SetRegView 64
    SetShellVarContext current
    StrCpy $Portable 0
    ${GetParameters} $0
    ClearErrors
    ${GetOptions} "$0" "/PORTABLE" $1
    ${IfNot} ${Errors}
        StrCpy $Portable 1
        ${If} $INSTDIR == "${AppHome}"
        ${OrIf} ${FileExists} "$INSTDIR\*.*"
            MessageBox MB_OK|MB_ICONSTOP "$(Unsafe)" /SD IDOK
            SetErrorLevel 3
            Abort
        ${EndIf}
    ${Else}
        ${If} ${Silent}
            SetErrorLevel 4
            Abort
        ${EndIf}
        StrCpy $INSTDIR "${AppHome}"
        ReadRegStr $1 HKCU "${AppKey}" "InstallLocation"
        ${If} $1 != "$INSTDIR"
        ${AndIf} ${FileExists} "$INSTDIR\*.*"
            MessageBox MB_OK|MB_ICONSTOP "$(Unsafe)" /SD IDOK
            SetErrorLevel 3
            Abort
        ${EndIf}
    ${EndIf}
FunctionEnd

Section "Inkk" Main
    SectionIn RO
    !insertmacro CheckAvailable
    SetOutPath "$INSTDIR"
    File /r "${PAYLOAD}\*"
    ${If} $Portable == 0
        WriteUninstaller "$INSTDIR\Uninstall.exe"
        CreateShortcut "$SMPROGRAMS\Inkk.lnk" "$INSTDIR\Inkk.exe"
        WriteRegStr HKCU "${AppKey}" "DisplayName" "Inkk"
        WriteRegStr HKCU "${AppKey}" "DisplayVersion" "${VERSION}"
        WriteRegStr HKCU "${AppKey}" "DisplayIcon" "$INSTDIR\Inkk.exe"
        WriteRegStr HKCU "${AppKey}" "InstallLocation" "$INSTDIR"
        WriteRegStr HKCU "${AppKey}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
        WriteRegDWORD HKCU "${AppKey}" "NoModify" 1
        WriteRegDWORD HKCU "${AppKey}" "NoRepair" 1
        WriteRegDWORD HKCU "${AppKey}" "EstimatedSize" ${SIZEKB}
    ${EndIf}
SectionEnd

Section /o "$(Shortcut)" Desktop
    ${If} $Portable == 0
        CreateShortcut "$DESKTOP\Inkk.lnk" "$INSTDIR\Inkk.exe"
        WriteRegDWORD HKCU "${AppKey}" "DesktopLink" 1
    ${EndIf}
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${Main} "$(AppInfo)$\r$\n$INSTDIR"
    !insertmacro MUI_DESCRIPTION_TEXT ${Desktop} "$(Shortcut)"
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Function un.onInit
    SetShellVarContext current
    SetRegView 64
    ReadRegStr $0 HKCU "${AppKey}" "InstallLocation"
    ${If} $INSTDIR != "${AppHome}"
    ${OrIf} $INSTDIR != $0
        MessageBox MB_OK|MB_ICONSTOP "$(Unsafe)" /SD IDOK
        SetErrorLevel 3
        Abort
    ${EndIf}
FunctionEnd

!macro RemoveMenu Key
    ReadRegStr $1 HKCU "${Key}" "InkkOwner"
    ${If} $1 == "$INSTDIR\Inkk.exe"
        DeleteRegValue HKCU "${Key}\command" ""
        DeleteRegKey /ifempty HKCU "${Key}\command"
        DeleteRegValue HKCU "${Key}" "Icon"
        DeleteRegValue HKCU "${Key}" ""
        DeleteRegValue HKCU "${Key}" "InkkOwner"
        DeleteRegKey /ifempty HKCU "${Key}"
    ${EndIf}
!macroend

Section "Uninstall"
    !insertmacro CheckAvailable
    ReadRegDWORD $0 HKCU "${AppKey}" "DesktopLink"
    ${If} $0 == 1
        Delete "$DESKTOP\Inkk.lnk"
    ${EndIf}
    Delete "$SMPROGRAMS\Inkk.lnk"
    !insertmacro RemoveMenu "Software\Classes\Directory\shell\Inkk.OpenFolder"
    !insertmacro RemoveMenu "Software\Classes\Directory\Background\shell\Inkk.OpenFolder"
    DeleteRegKey HKCU "${AppKey}"
    !include "${CLEANLIST}"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"
SectionEnd
