; Inno Setup script for GTK Board.
;
;   "C:\Users\<you>\AppData\Local\Programs\Inno Setup 6\ISCC.exe" packaging\windows\gtk-board.iss
;
; The payload is built first by package.sh into dist\GTKBoard.

#define MyAppName "GTK Board"
#ifndef MyAppVersion
  #define MyAppVersion "0.1.0"
#endif
#ifndef MyAppNumericVersion
  #define MyAppNumericVersion "0.1.0.0"
#endif
#ifndef MyCompression
  #define MyCompression "lzma2/max"
#endif
#define MyAppPublisher "GTK Board"
#define MyAppExeName "gtk-board.exe"
#define BundleDir "..\..\dist\GTKBoard"

[Setup]
AppId={{03C2F7D4-5520-4808-88BB-C3F87F68940A}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
VersionInfoVersion={#MyAppNumericVersion}
VersionInfoProductName={#MyAppName}
VersionInfoProductVersion={#MyAppNumericVersion}
VersionInfoProductTextVersion={#MyAppVersion}
DefaultDirName={localappdata}\Programs\GTK Board
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Per-user install: config.json lives beside the exe and the app must be able to rewrite it.
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\..\dist
OutputBaseFilename=GTKBoard-{#MyAppVersion}-Setup
SetupIconFile=..\..\static\logo\logo.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression={#MyCompression}
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Keep an existing engine list on upgrade/reinstall.
Source: "{#BundleDir}\config.json"; DestDir: "{app}"; Flags: onlyifdoesntexist
Source: "{#BundleDir}\*"; DestDir: "{app}"; Excludes: "\config.json"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; WorkingDir: "{app}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent
