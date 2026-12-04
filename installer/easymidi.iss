; Instalador de EasyMIDI para OBS Studio (Windows x64). Instala en %ProgramData%\obs-studio\plugins
#define AppVersion GetEnv("EASYMIDI_VERSION")
[Setup]
AppId={{6B1E7A52-4C0D-4D6F-9B5E-0A1B2C3D4E5F}
AppName=EasyMIDI para OBS Studio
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
FinishedLabel=EasyMIDI se instaló. Cierra y vuelve a abrir OBS Studio y busca el dock en Docks > EasyMIDI.
