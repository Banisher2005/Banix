; Banix Windows Installer (Inno Setup 6)
; Compiles with: iscc /DMyAppVersion=0.1.0-preview /DStagingDir=... installer\banix.iss

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0-preview"
#endif
#ifndef StagingDir
  #define StagingDir "..\dist-staging"
#endif
#ifndef OutputDir
  #define OutputDir "..\dist-release"
#endif

[Setup]
AppId={{8B6E4A2F-1C39-4E81-A0D2-9F4B3E7C1D01}
AppName=Banix
AppVersion={#MyAppVersion}
AppPublisher=Banix Contributors
AppPublisherURL=https://github.com/Banisher2005/Banix
DefaultDirName={localappdata}\Programs\Banix
DefaultGroupName=Banix
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir={#OutputDir}
OutputBaseFilename=Banix-Setup-{#MyAppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes
RestartApplications=no
UninstallDisplayIcon={app}\banix-ui.exe

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "autostart"; Description: "Start Banix Audio Engine automatically when signing into Windows"; GroupDescription: "Startup:"; Flags: unchecked

[Files]
Source: "{#StagingDir}\banixd.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\banix-ui.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\banixctl.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#StagingDir}\soxr.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
; Virtual driver hook for v0.2.0 (Driver Edition): ships when banixdrv.sys + banixdrv.cat are bundled
#ifdef IncludeDriver
Source: "{#StagingDir}\driver\*"; DestDir: "{app}\driver"; Flags: ignoreversion recursesubdirs createallsubdirs
#endif

[Icons]
Name: "{autoprograms}\Banix"; Filename: "{app}\banix-ui.exe"
Name: "{autoprograms}\Banix Engine (Tray)"; Filename: "{app}\banixd.exe"
Name: "{autodesktop}\Banix"; Filename: "{app}\banix-ui.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\banixd.exe"; Parameters: "--install-autostart"; Tasks: autostart; Flags: runhidden waituntilterminated
#ifdef IncludeDriver
Filename: "pnputil.exe"; Parameters: "/add-driver ""{app}\driver\banixdrv.inf"" /install"; Flags: runhidden waituntilterminated; Check: IsAdminInstallMode
#endif

[UninstallRun]
Filename: "{app}\banixd.exe"; Parameters: "--restore-default-device"; Flags: runhidden waituntilterminated; RunOnceId: "BanixRestoreDefaultDevice"
Filename: "{app}\banixd.exe"; Parameters: "--uninstall-autostart"; Flags: runhidden waituntilterminated; RunOnceId: "BanixRemoveAutostart"
#ifdef IncludeDriver
Filename: "pnputil.exe"; Parameters: "/delete-driver banixdrv.inf /uninstall"; Flags: runhidden waituntilterminated; Check: IsAdminInstallMode; RunOnceId: "BanixUninstallDriver"
#endif

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode: Integer;
begin
  if CurStep = ssInstall then
  begin
    { Ensure running background engine/UI instances are stopped before replacing binaries }
    Exec('taskkill.exe', '/F /IM banix-ui.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Exec('taskkill.exe', '/F /IM banixd.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  ResultCode: Integer;
begin
  if CurUninstallStep = usUninstall then
  begin
    Exec('taskkill.exe', '/F /IM banix-ui.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
    Exec('taskkill.exe', '/F /IM banixd.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  end;
end;
