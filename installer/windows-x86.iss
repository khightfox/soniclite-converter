; SonicLite Converter — Windows x86 (32-bit) Inno Setup Script
; Strictly bundles x86 (32-bit) matching architecture files ONLY.
; Requires verified 32-bit (i386 / PE 0x014C) FFmpeg binaries in ..\external\ffmpeg\win32\.

#define MyAppName "SonicLite Converter"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "SonicLite Contributors"
#define MyAppURL "https://github.com/khightfox/soniclite-converter"
#define MyAppExeName "SonicLite.exe"

[Setup]
AppId={{8E92D6F4-4B7A-4F8B-91D2-7E5A12C48932}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion} (x86)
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
ArchitecturesAllowed=x86compatible
MinVersion=10.0
OutputDir=..\release\x86
OutputBaseFilename=SonicLite-x86-Setup
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName} {#MyAppVersion} (x86)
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
; Main native Win32 x86 executable (statically linked CRT + SQLite)
Source: "..\build\win32\Release\SonicLite.exe"; DestDir: "{app}"; Flags: ignoreversion
; Matching x86 (32-bit) FFmpeg and FFprobe binaries + license (must be verified 0x014C binaries)
Source: "..\external\ffmpeg\win32\ffmpeg.exe"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
Source: "..\external\ffmpeg\win32\ffprobe.exe"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
Source: "..\external\ffmpeg\win32\LICENSE.txt"; DestDir: "{app}\ffmpeg"; Flags: ignoreversion
; License, notices, and documentation
Source: "..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent
