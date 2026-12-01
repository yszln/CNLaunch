; CNLaunch installer (Inno Setup 6).  Build:
;   iscc /DAppVersion=1.0.0 installer\cnlaunch.iss
; Output: dist\CNLaunch-Setup-<version>.exe
#ifndef AppVersion
  #define AppVersion "1.0.0"
#endif

[Setup]
AppId={{7D2C4F10-3B8E-4C57-A9D1-5E6A0B1C2D34}
AppName=CNLaunch
AppVersion={#AppVersion}
AppPublisher=CNLaunch
DefaultDirName={autopf}\CNLaunch
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir=..\dist
OutputBaseFilename=CNLaunch-Setup-{#AppVersion}
SetupIconFile=..\assets\icon.ico
UninstallDisplayIcon={app}\cnlaunch.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "chinese"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "开机自动启动 CNLaunch"; GroupDescription: "附加任务:"
Name: "desktopicon"; Description: "创建桌面快捷方式"; GroupDescription: "附加任务:"; Flags: unchecked

[Files]
Source: "..\build\cnlaunch.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\CNLaunch"; Filename: "{app}\cnlaunch.exe"
Name: "{autodesktop}\CNLaunch"; Filename: "{app}\cnlaunch.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "CNLaunch"; ValueData: """{app}\cnlaunch.exe"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\cnlaunch.exe"; Description: "立即运行 CNLaunch"; Flags: nowait postinstall skipifsilent

[Code]
procedure KillApp;
var
  rc: Integer;
begin
  Exec('taskkill.exe', '/F /IM cnlaunch.exe', '', SW_HIDE, ewWaitUntilTerminated, rc);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  KillApp;
  Result := '';
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usUninstall then
    KillApp;
end;
