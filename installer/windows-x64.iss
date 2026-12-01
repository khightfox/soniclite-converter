; SonicLite Converter — Windows x64 Inno Setup Script
; Strictly bundles x64 (64-bit) matching architecture files only.

#define MyAppName "SonicLite Converter"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "SonicLite Contributors"
#define MyAppURL "https://github.com/khightfox/soniclite-converter"
#define MyAppExeName "SonicLite.exe"

[Setup]
AppId={{8E92D6F4-4B7A-4F8B-91D2-7E5A12C48964}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion} (x64)
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
; Do not require administrator privileges for normal per-user installation
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
OutputDir=..\release\x64
OutputBaseFilename=SonicLite-x64-Setup
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion} (x64)
LicenseFile=..\LICENSE
InfoAfterFile=..\THIRD_PARTY_NOTICES.md
Compression=lzma2/normal
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
; Main native Win32 x64 executable (statically linked CRT + SQLite)
Source: "..\build\win64\Release\SonicLite.exe"; DestDir: "{app}"; Flags: ignoreversion
; Matching x64 LGPL FFmpeg and FFprobe binaries + license
Source: "..\external\ffmpeg\win64\ffmpeg.exe"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
Source: "..\external\ffmpeg\win64\ffprobe.exe"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
Source: "..\external\ffmpeg\win64\LICENSE.txt"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
; License, notices, and documentation
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
