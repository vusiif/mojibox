; Installer of Mojibox, for one user and without administrator rights. Built by scripts/Build-Installer.ps1
; from a finished package folder, so it holds exactly the files of the portable ZIP.
; Settings (HKCU\Software\Toolbox, %APPDATA%\Toolbox) are shared with the portable version and stay after an uninstall.
#ifndef SourceDir
  #error Run scripts/Build-Installer.ps1
#endif

[Setup]
; Never change the id: it is how an update finds the installed version.
AppId={{6E0B5B0C-6E54-4C53-9E0B-3C4B7C1E8A52}
AppName=Mojibox
AppVersion={#Version}
AppVerName=Mojibox {#Version}
AppPublisher=IceLolly
AppPublisherURL=https://icelolly.org/
AppSupportURL=https://github.com/vusiif/mojibox/issues
AppUpdatesURL=https://github.com/vusiif/mojibox/releases
VersionInfoVersion={#Version}
VersionInfoProductName=Mojibox
MinVersion=10.0.17763
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
DefaultDirName={autopf}\Mojibox
DisableProgramGroupPage=yes
DisableDirPage=auto
UsePreviousTasks=yes
CloseApplications=yes
RestartApplications=no
SetupIconFile={#SourcePath}\..\app\Mojibox.ico
UninstallDisplayIcon={app}\Mojibox.ico
UninstallDisplayName=Mojibox
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename={#OutputName}

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "zh_CN"; MessagesFile: "compiler:Languages\ChineseSimplified.isl"
Name: "zh_TW"; MessagesFile: "compiler:Languages\ChineseTraditional.isl"

[CustomMessages]
en.ShortcutName=Mojibox
zh_CN.ShortcutName=拾遗匣 Mojibox
zh_TW.ShortcutName=拾遺匣 Mojibox
en.StillRunning=Mojibox is still running. Close it, then try again.
zh_CN.StillRunning=拾遗匣还在运行。请先关闭它，再重试。
zh_TW.StillRunning=拾遺匣還在執行。請先關閉它，再重試。

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourcePath}\..\app\Mojibox.ico"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{cm:ShortcutName}"; Filename: "{app}\Mojibox.exe"; IconFilename: "{app}\Mojibox.ico"
Name: "{autodesktop}\{cm:ShortcutName}"; Filename: "{app}\Mojibox.exe"; IconFilename: "{app}\Mojibox.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\Mojibox.exe"; Description: "{cm:LaunchProgram,Mojibox}"; Flags: nowait postinstall skipifsilent

[Code]
// Windows does not let a running program be opened for writing.
function IsRunning: Boolean;
var
  Stream: TFileStream;
  Path: String;
begin
  Result := False;
  Path := ExpandConstant('{app}\Mojibox.exe');
  if not FileExists(Path) then Exit;
  try
    Stream := TFileStream.Create(Path, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := True;
  end;
end;

// Otherwise the files in use would stay behind.
function InitializeUninstall: Boolean;
begin
  Result := True;
  while Result and IsRunning do
    Result := SuppressibleMsgBox(CustomMessage('StillRunning'), mbError, MB_RETRYCANCEL, IDCANCEL) = IDRETRY;
end;
