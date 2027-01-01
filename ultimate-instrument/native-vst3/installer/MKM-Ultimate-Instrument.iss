#define AppName "MKM Ultimate Instrument"
#define AppVersion "0.1.0"
[Setup]
AppId={{B72C2B2A-5F4D-4F4D-A3A2-7A4B3D8C9E10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=MKM
DefaultDirName={autopf}\MKM Ultimate Instrument
DisableDirPage=yes
DisableProgramGroupPage=yes
OutputDir=..\installer-output
OutputBaseFilename=MKM-Ultimate-Instrument-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64
ArchitecturesInstallIn64BitMode=x64
PrivilegesRequired=admin
Uninstallable=yes

[Files]
Source: "..\..\..\..\artifacts\*"; DestDir: "{commoncf}\VST3"; Flags: ignoreversion recursesubdirs createallsubdirs

[Messages]
WelcomeLabel2=This installs the MKM Ultimate Instrument VST3 into the shared Windows VST3 folder for compatible music production software.
