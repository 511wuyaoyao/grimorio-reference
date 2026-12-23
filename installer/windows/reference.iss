[Setup]
AppId={{286869C8-E360-4049-A44A-F995492454AA}
AppName=Grimorio Reference
AppVersion=0.1.31.1
AppVerName=Grimorio Reference 0.1.31-r1
AppPublisher=Grimorio Reference contributors
AppPublisherURL=https://github.com/511wuyaoyao/grimorio-reference
AppSupportURL=https://github.com/511wuyaoyao/grimorio-reference/issues
AppUpdatesURL=https://github.com/511wuyaoyao/grimorio-reference/releases
VersionInfoVersion=0.1.31.1
DefaultDirName={localappdata}\Programs\Grimorio Reference
DefaultGroupName=Grimorio Reference
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\..\LICENSE.md
SetupIconFile=..\..\app\icono\grimorio.ico
UninstallDisplayIcon={app}\grimorio.exe
OutputDir=..\..\dist
OutputBaseFilename=Grimorio-Reference-0.1.31-r1-windows-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
[Languages]
Name: "chinesesimplified"; MessagesFile: "ChineseSimplified.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"
[Files]
Source: "..\..\dist\Grimorio\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{userprograms}\Grimorio Reference"; Filename: "{app}\grimorio.exe"
[Run]
Filename: "{app}\grimorio.exe"; Description: "{cm:LaunchProgram,Grimorio Reference}"; Flags: nowait postinstall skipifsilent
