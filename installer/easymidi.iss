; EasyMIDI installer for OBS Studio (Windows x64). Installs to %ProgramData%\obs-studio\plugins
#define AppVersion GetEnv("EASYMIDI_VERSION")
[Setup]
AppId={{6B1E7A52-4C0D-4D6F-9B5E-0A1B2C3D4E5F}
AppName=EasyMIDI
AppVersion={#AppVersion}
AppPublisher=joropito
DefaultDirName={commonappdata}\obs-studio\plugins\easymidi
DisableDirPage=yes
DisableProgramGroupPage=yes
Uninstallable=yes
PrivilegesRequired=admin
ArchitecturesInstallIn64BitMode=x64compatible
ArchitecturesAllowed=x64compatible
OutputDir=..\dist
OutputBaseFilename=EasyMIDI-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
[Files]
Source: "..\release\easymidi\easymidi\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion
[Messages]
FinishedLabel=EasyMIDI has been installed. Restart OBS Studio and open Docks > EasyMIDI.
