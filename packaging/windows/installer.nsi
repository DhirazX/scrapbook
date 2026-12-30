; scrapbook's installer: for the person who runs it, without administrator rights. Made by package.sh.
; Silent: /S. It never looks at, moves or removes anyone's pages, journal or settings.
Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true
!include MUI2.nsh
!include LogicLib.nsh
!include WinVer.nsh
!include x64.nsh

!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\scrapbook"

Name "scrapbook"
OutFile "${OUTPUT}"
InstallDir "$LOCALAPPDATA\Programs\scrapbook"
BrandingText "scrapbook ${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey ProductName "scrapbook"
VIAddVersionKey FileDescription "scrapbook installer"
VIAddVersionKey FileVersion "${VERSION}"
VIAddVersionKey ProductVersion "${VERSION}"
VIAddVersionKey LegalCopyright "Free software: GNU GPL, version 3 or later"

!define MUI_ICON "scrapbook.ico"
!define MUI_UNICON "scrapbook.ico"
!define MUI_COMPONENTSPAGE_NODESC
!define MUI_FINISHPAGE_RUN "$INSTDIR\scrapbook.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open scrapbook"
!define MUI_UNCONFIRMPAGE_TEXT_TOP "scrapbook will be removed. Your pages, journal and settings stay where they are."
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Var HadIcon

; Windows does not let a program that is running be written to. Ends with 2 if it is.
!macro WaitUntilClosed un
Function ${un}WaitUntilClosed
    again:
    ${IfNot} ${FileExists} "$INSTDIR\scrapbook.exe"
        Return
    ${EndIf}
    ClearErrors
    FileOpen $0 "$INSTDIR\scrapbook.exe" a
    ${IfNot} ${Errors}
        FileClose $0
        Return
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONINFORMATION "scrapbook is open. Close it, then try again." /SD IDCANCEL IDRETRY again
    SetErrorLevel 2
    Quit
FunctionEnd
!macroend
!insertmacro WaitUntilClosed ""
!insertmacro WaitUntilClosed "un."

Function .onInit
    ${IfNot} ${RunningX64}
    ${OrIfNot} ${AtLeastWin10}
        MessageBox MB_OK|MB_ICONSTOP "scrapbook needs 64-bit Windows 10 or newer." /SD IDOK
        SetErrorLevel 3
        Quit
    ${EndIf}
    SetRegView 64
    SetShellVarContext current
    Call WaitUntilClosed
FunctionEnd

Section "scrapbook" Main
    SectionIn RO
    Call WaitUntilClosed
    ; An older version takes its own files away first, so none are left between the new ones.
    ${If} ${FileExists} "$DESKTOP\scrapbook.lnk"
        StrCpy $HadIcon 1
    ${EndIf}
    ${If} ${FileExists} "$INSTDIR\uninstall.exe"
        ExecWait '"$INSTDIR\uninstall.exe" /S _?=$INSTDIR' $0
        ${If} $0 <> 0
            MessageBox MB_OK|MB_ICONSTOP "The older version could not be removed, so nothing was installed." /SD IDOK
            SetErrorLevel 2
            Quit
        ${EndIf}
    ${EndIf}
    SetOutPath "$INSTDIR"
    ClearErrors
    File /r "${FILES}\*"
    WriteUninstaller "$INSTDIR\uninstall.exe"
    ${If} ${Errors}
        MessageBox MB_OK|MB_ICONSTOP "Not everything could be written to $INSTDIR. Is the disk full?" /SD IDOK
        SetErrorLevel 4
        Quit
    ${EndIf}
    CreateShortcut "$SMPROGRAMS\scrapbook.lnk" "$INSTDIR\scrapbook.exe"
    ${If} $HadIcon == 1
        CreateShortcut "$DESKTOP\scrapbook.lnk" "$INSTDIR\scrapbook.exe"
    ${EndIf}
    WriteRegStr HKCU "${KEY}" DisplayName "scrapbook"
    WriteRegStr HKCU "${KEY}" DisplayVersion "${VERSION}"
    WriteRegStr HKCU "${KEY}" DisplayIcon "$INSTDIR\scrapbook.exe"
    WriteRegStr HKCU "${KEY}" InstallLocation "$INSTDIR"
    WriteRegStr HKCU "${KEY}" UninstallString '"$INSTDIR\uninstall.exe"'
    WriteRegStr HKCU "${KEY}" QuietUninstallString '"$INSTDIR\uninstall.exe" /S'
    WriteRegDWORD HKCU "${KEY}" EstimatedSize ${SIZE}
    WriteRegDWORD HKCU "${KEY}" NoModify 1
    WriteRegDWORD HKCU "${KEY}" NoRepair 1
SectionEnd

Section /o "Icon on the desktop" Icon
    CreateShortcut "$DESKTOP\scrapbook.lnk" "$INSTDIR\scrapbook.exe"
SectionEnd

Function un.onInit
    SetRegView 64
    SetShellVarContext current
    Call un.WaitUntilClosed
FunctionEnd

Section "Uninstall"
    ; By name, one by one: anything else in the folder is not ours, and stays.
    !include "remove.nsh"
    Delete "$INSTDIR\uninstall.exe"
    SetOutPath "$TEMP"
    RMDir "$INSTDIR"
    Delete "$SMPROGRAMS\scrapbook.lnk"
    Delete "$DESKTOP\scrapbook.lnk"
    DeleteRegKey HKCU "${KEY}"
SectionEnd
