#define AppName "MKM Voice-to-MIDI"
#define AppVersion "1.0.0"
#define AppPublisher "Mr Kleff Musik Studio"
#define AppExeName "MKM Voice-to-MIDI.exe"

[Setup]
AppId={{7D3DDF29-8F7A-4B87-93A8-3D86D8A20C61}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher={#AppPublisher}
DefaultDirName={autopf}\MKM Voice-to-MIDI
DefaultGroupName={#AppName}
OutputDir=..\..\dist
OutputBaseFilename=MKM_VoiceToMIDI_Setup_{#AppVersion}_x64
ArchitecturesInstallIn64BitMode=x64
ArchitecturesAllowed=x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\\..\\logo.ico
PrivilegesRequired=admin
UninstallDisplayIcon={app}\{#AppExeName}

[Files]
Source: "..\..\build\Release\MKM Voice-to-MIDI.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\logo.jpg"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional icons:"; Flags: unchecked

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName}"; Flags: postinstall nowait skipifsilent
