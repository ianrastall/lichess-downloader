; Installs Lichess Downloader for the current user. Made by build.ps1, which supplies Version and Payload.
; With /DTest it has a name and identity of its own and keeps its shortcut in its own folder,
; so that a trial never touches the real one or the Start menu.
#ifdef Test
  #define Name "Lichess Downloader Test"
  #define Id "BF5F6469-2C68-43AA-9243-9834690648B6"
  #define Model "Oberon.LichessDownloader.Test"
  #define Start "{app}\start"
#else
  #define Name "Lichess Downloader"
  #define Id "415BE06A-A12F-4EDA-9872-93F0BD5D5910"
  #define Model "Oberon.LichessDownloader"
  #define Start "{userprograms}"
#endif

[Setup]
; The AppId never changes, so that a new version updates the one that is there.
AppId={{{#Id}}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
AppPublisher=Oberon
VersionInfoVersion={#Version}
UninstallDisplayName={#Name}
UninstallDisplayIcon={app}\LichessDownloader.exe
DefaultDirName={localappdata}\Programs\{#Name}
DisableProgramGroupPage=yes
DisableDirPage=auto
DisableReadyPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputBaseFilename={#StringChange(Name, " ", "")}Setup
SetupIconFile=..\app\AppIcon.ico
WizardStyle=modern dark windows11
; The program holds this while it is open. Setup and removal ask to close it first.
AppMutex={#Model}
CloseApplications=no
SolidCompression=yes
Compression=lzma2/max

; What an earlier version had and this one has not
[InstallDelete]
Type: filesandordirs; Name: "{app}\licences"

[Files]
Source: "{#Payload}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{#Start}\{#Name}"; Filename: "{app}\LichessDownloader.exe"; WorkingDir: "{app}"; AppUserModelID: "{#Model}"; Comment: "Games, puzzles and evaluations from Lichess"

[Run]
Filename: "{app}\LichessDownloader.exe"; Description: "Open {#Name}"; Flags: postinstall nowait skipifsilent

; Downloads and settings stay when the program is removed. Settings are in %LOCALAPPDATA%\Lichess Downloader.
