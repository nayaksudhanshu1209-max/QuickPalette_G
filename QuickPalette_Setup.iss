; QuickPalette Windows Installer Script (Inno Setup 6.x / 7.x)
; Supports both Per-User install (no Admin UAC required) and All-Users install!
; Build via:  iscc /DMyAppExe="build\Release\QuickPalette.exe" QuickPalette_Setup.iss

#define MyAppName "QuickPalette"
#ifndef MyAppVersion
  #define MyAppVersion "2.0.0"
#endif
#define MyAppPublisher "QuickPalette"
#define MyAppExeName "QuickPalette.exe"
#ifndef MyAppExe
  #define MyAppExe "build\Release\QuickPalette.exe"
#endif

[Setup]
AppId={{8D6B2A4E-9B4C-4F12-A3E7-6C1E9D2F5A81}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Per-user by default (no admin UAC needed); user or /ALLUSERS can switch to All Users
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog commandline
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=dist
OutputBaseFilename=QuickPalette-Setup-{#MyAppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\{#MyAppExeName}
; Gracefully closes running QuickPalette before upgrade or uninstall
AppMutex=QuickPaletteSingleInstanceMutex
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startup"; Description: "Start {#MyAppName} silently when Windows starts"; GroupDescription: "Startup:"

[Files]
Source: "{#MyAppExe}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Optional autostart (matches QuickPalette's built-in Startup checkbox)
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
    // Marker tells QuickPalette to run in Installed Mode (config.ini in %APPDATA%\QuickPalette)
    SaveStringToFile(ExpandConstant('{app}\installed.marker'), 'installed', False);
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  DataDir: string;
begin
  if CurUninstallStep = usPostUninstall then
  begin
    DataDir := ExpandConstant('{userappdata}\QuickPalette');
    if DirExists(DataDir) then
    begin
      if MsgBox('Do you also want to remove your saved QuickPalette settings and bangs in:' + #13#10 + DataDir + '?',
                mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
      begin
        DelTree(DataDir, True, True, True);
      end;
    end;
  end;
end;
