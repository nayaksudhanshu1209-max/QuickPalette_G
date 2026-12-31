; QuickPalette Windows Installer Script (Inno Setup 6.x)
; Single canonical installer used by both local builds and GitHub Actions.
; Per-user by default (no Admin UAC required); startup is strictly OPT-IN (unchecked by default).
; Build via: iscc /DMyAppDir="build\Release" /DOutDir="dist_installer" QuickPalette_Setup.iss

#define MyAppName "QuickPalette"
#ifndef MyAppVersion
  #define MyAppVersion "2.0.0"
#endif
#define MyAppPublisher "QuickPalette Contributors"
#define MyAppURL "https://github.com/nayaksudhanshu1209-max/QuickPalette_G"
#define MyAppExeName "QuickPalette.exe"
#ifndef MyAppDir
  #define MyAppDir "build\Release"
#endif
#ifndef OutDir
  #define OutDir "dist_installer"
#endif

[Setup]
AppId={{8D6B2A4E-9B4C-4F12-A3E7-6C1E9D2F5A81}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}/issues
AppUpdatesURL={#MyAppURL}/releases
VersionInfoVersion={#MyAppVersion}.0
VersionInfoCompany={#MyAppPublisher}
VersionInfoDescription={#MyAppName} Setup
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppVersion}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Per-user install by default (no unnecessary UAC elevation); user may override via dialog/commandline
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutDir}
OutputBaseFilename=QuickPalette-Setup-{#MyAppVersion}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#MyAppName}
UninstallDisplayIcon={app}\{#MyAppExeName}
AppMutex=QuickPaletteSingleInstanceMutex
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startup"; Description: "Start {#MyAppName} silently when Windows starts (optional)"; GroupDescription: "Startup:"; Flags: unchecked

[Files]
Source: "{#MyAppDir}\QuickPalette.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyAppDir}\qp_texify_ocr.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyAppDir}\onnxruntime.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#MyAppDir}\texify_checksums.sha256"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Optional autostart ONLY when user explicitly checks the Startup task (unchecked by default)
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "QuickPalette"; ValueData: """{app}\{#MyAppExeName}"" --silent"; Tasks: startup; Flags: uninsdeletevalue

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName}"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: files; Name: "{app}\installed.marker"

[Code]
procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssPostInstall then
  begin
    // Marker tells QuickPalette to store user settings in %APPDATA%\QuickPalette
    SaveStringToFile(ExpandConstant('{app}\installed.marker'), 'installed', False);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: string;
begin
  if CurUninstallStep = usUninstall then
  begin
    // Always remove HKCU startup value on uninstall even if user enabled it later from QuickPalette Settings
    RegDeleteValue(HKEY_CURRENT_USER, 'Software\Microsoft\Windows\CurrentVersion\Run', 'QuickPalette');
  end;
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{userappdata}\QuickPalette');
    if DirExists(DataDir) then
    begin
      if MsgBox('Do you also want to remove your saved QuickPalette settings and history in:' + #13#10 + DataDir + '?',
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        DelTree(DataDir, True, True, True);
      end;
    end;
  end;
end;
