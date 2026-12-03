; Banix Windows Installer (Inno Setup 6)
; Compiles with: iscc /DMyAppVersion=0.4.0-preview /DStagingDir=... installer\banix.iss

#ifndef MyAppVersion
  #define MyAppVersion "0.4.0-preview"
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

[UninstallDelete]
Type: files; Name: "{localappdata}\Banix\logs\*"
Type: files; Name: "{localappdata}\Banix\reports\*"
Type: files; Name: "{localappdata}\Banix\window-state.json"
Type: files; Name: "{localappdata}\Banix\default_device_backup.json"
Type: dirifempty; Name: "{localappdata}\Banix\logs"
Type: dirifempty; Name: "{localappdata}\Banix\reports"
Type: dirifempty; Name: "{localappdata}\Banix"

[Code]
function IsWebView2Installed(): Boolean;
var
  Ver: String;
begin
  Result :=
    (RegQueryStringValue(HKLM, 'SOFTWARE\WOW6432Node\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Ver) and (Ver <> '')) or
    (RegQueryStringValue(HKLM, 'SOFTWARE\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Ver) and (Ver <> '')) or
    (RegQueryStringValue(HKCU, 'Software\Microsoft\EdgeUpdate\Clients\{F3017226-FE2A-4295-8BDF-00C3A9A7E4C5}', 'pv', Ver) and (Ver <> ''));
end;

function IsVcRedistInstalled(): Boolean;
var
  Installed: Cardinal;
begin
  Result :=
    RegQueryDWordValue(HKLM, 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64', 'Installed', Installed) and
    (Installed = 1);
end;

function InitializeSetup(): Boolean;
begin
  Result := True;
  if not WizardSilent() then
  begin
    if not IsWebView2Installed() then
    begin
      if MsgBox('Banix requires the Microsoft Edge WebView2 Runtime to display the console. Continue installation anyway? (Download at https://developer.microsoft.com/en-us/microsoft-edge/webview2/)', mbConfirmation, MB_YESNO) = IDNO then
      begin
        Result := False;
        Exit;
      end;
    end;
    if not IsVcRedistInstalled() then
    begin
      if MsgBox('Visual C++ 2015-2022 x64 Redistributable was not detected. Download from https://aka.ms/vs/17/release/vc_redist.x64.exe if Banix fails to launch. Continue?', mbConfirmation, MB_YESNO) = IDNO then
      begin
        Result := False;
        Exit;
      end;
    end;
  end;
end;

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
