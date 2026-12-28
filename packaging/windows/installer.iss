; Windows installer (Inno Setup 6), built by .github/workflows/release.yml:
;   iscc /DAppVersion=<git describe> /DSourceDir=<windeployqt folder> /DOutputDir=<dist> installer.iss
; Installs for the current user (no admin prompt) with a Start-menu entry, an optional desktop icon and an uninstaller.

#ifndef AppVersion
  #define AppVersion "dev"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\build-release\deploy"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\dist"
#endif

[Setup]
AppId={{C946ED0B-D48E-4255-8794-4C2F197B6B00}
AppName=Jovian Skies
AppVersion={#AppVersion}
AppVerName=Jovian Skies {#AppVersion}
AppPublisher=Jovian Skies
AppPublisherURL=https://github.com/kylemallory/JovianSkies
DefaultDirName={autopf}\Jovian Skies
DefaultGroupName=Jovian Skies
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=Jovian_Skies-{#AppVersion}-Setup
SetupIconFile=jovian-skies.ico
UninstallDisplayIcon={app}\jovian-skies.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Jovian Skies"; Filename: "{app}\jovian-skies.exe"
Name: "{autodesktop}\Jovian Skies"; Filename: "{app}\jovian-skies.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\jovian-skies.exe"; Description: "{cm:LaunchProgram,Jovian Skies}"; Flags: nowait postinstall skipifsilent
