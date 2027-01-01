; Bleed installer (Inno Setup 6).
;
; Version single source is theme.blood VERSION (build.ps1 stamps the PE
; file/product versions and rewrites package.blood from it). Keep
; AppVersion below in sync with theme.blood when bumping.
;
; Build (never run the produced setup interactively in CI):
;   ISCC /DPayloadDir=<dir with bleed.exe + bleed-cli.exe> installer\bleed.iss
; Override OutputDir with /O<dir> to keep outputs out of the repo.

#ifndef PayloadDir
  #define PayloadDir ".."
#endif
#define AppVersion "0.1.1"

[Setup]
AppId={{8F3A2C1E-7B4D-4E9A-B52F-1D6C8A90E317}
AppName=Bleed
AppVersion={#AppVersion}
AppVerName=Bleed {#AppVersion}
VersionInfoVersion=0.1.1.0
AppPublisher=nathwn12
DefaultDirName={autopf}\Bleed
DefaultGroupName=Bleed
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputDir=..
OutputBaseFilename=bleed-setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "{#PayloadDir}\bleed.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\bleed-cli.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\Bleed"; Filename: "{app}\bleed.exe"
Name: "{autodesktop}\Bleed"; Filename: "{app}\bleed.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\bleed.exe"; Description: "Launch Bleed"; Flags: nowait postinstall skipifsilent
