#ifndef AppVersion
  #error AppVersion is required
#endif
#ifndef PackageDir
  #error PackageDir is required
#endif
#ifndef OutputDir
  #error OutputDir is required
#endif

[Setup]
AppId={{E4CA757A-D62C-4B54-8128-F71D88DB725A}
AppName=Endstone Manager
AppVersion={#AppVersion}
AppPublisher=BuilderH7X
AppPublisherURL=https://github.com/BuilderH7X/endstone-manager
AppSupportURL=https://github.com/BuilderH7X/endstone-manager/issues
DefaultDirName={localappdata}\Programs\Endstone Manager
DefaultGroupName=Endstone Manager
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
MinVersion=10.0.17763
CloseApplications=no
RestartApplications=no
WizardStyle=modern
DisableWelcomePage=no
Compression=lzma2
SolidCompression=yes
OutputDir={#OutputDir}
OutputBaseFilename=EndstoneManager-{#AppVersion}-Windows-x64-Setup
SetupIconFile=..\resources\branding\endstone_manager.ico
WizardImageFile=..\resources\branding\installer.bmp
UninstallDisplayIcon={app}\EndstoneManager.exe
LicenseFile=..\LICENSE
VersionInfoVersion={#AppVersion}

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked

[Files]
Source: "{#PackageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Endstone Manager"; Filename: "{app}\EndstoneManager.exe"
Name: "{autodesktop}\Endstone Manager"; Filename: "{app}\EndstoneManager.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\EndstoneManager.exe"; Description: "Launch Endstone Manager"; Flags: nowait postinstall skipifsilent
