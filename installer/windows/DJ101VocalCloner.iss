; DJ 101 VocalCloner - Unified Windows Installer (Standalone App + VST3 Plugin)
; Compiled with Inno Setup 6 (ISCC.exe)

#define MyAppName "DJ 101 VocalCloner"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "DJ 101"
#define MyAppExeName "DJ 101 VocalCloner.exe"

[Setup]
AppId={{8D6B4F12-101A-4D7E-9A11-0101C104E201}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
OutputDir=..\..\dist
OutputBaseFilename=DJ101-VocalCloner-Windows-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
UninstallDisplayIcon={app}\{#MyAppExeName}

[Types]
Name: "full"; Description: "Full installation (Standalone Studio App + VST3 Plugin)"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "standalone"; Description: "DJ 101 VocalCloner Standalone Studio App"; Types: full custom
Name: "vst3"; Description: "DJ 101 VocalCloner VST3 Plugin (FL Studio, Ableton, Cubase, Reaper, Studio One)"; Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Create a &Desktop shortcut for the Standalone Studio App"; GroupDescription: "Additional shortcuts:"; Components: standalone

[Files]
; Standalone Studio executable
Source: "..\..\build\VocalCloner_artefacts\Release\Standalone\DJ 101 VocalCloner.exe"; DestDir: "{app}"; Components: standalone; Flags: ignoreversion
; VST3 Plugin bundle (standard 64-bit system VST3 folder)
Source: "..\..\build\VocalCloner_artefacts\Release\VST3\DJ 101 VocalCloner.vst3\*"; DestDir: "{commoncf}\VST3\DJ 101 VocalCloner.vst3"; Components: vst3; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Components: standalone; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "Launch {#MyAppName} Standalone Studio"; Components: standalone; Flags: nowait postinstall skipifsilent
