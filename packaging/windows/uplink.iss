#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef StagingDir
  #define StagingDir "staging"
#endif
#ifndef OutputDir
  #define OutputDir "dist"
#endif
#ifndef OutputBaseFilename
  #define OutputBaseFilename "uplink-" + AppVersion + "-windows-x86_64-setup"
#endif

[Setup]
AppId={{6F5B3D1C-4C19-4C0E-9F63-8B4A7E2D9B11}
AppName=Uplink
AppVersion={#AppVersion}
AppVerName=Uplink {#AppVersion}
AppPublisher=gbordiga
AppPublisherURL=https://github.com/gbordiga/uplink
AppSupportURL=https://github.com/gbordiga/uplink/issues
AppUpdatesURL=https://github.com/gbordiga/uplink/releases
DefaultDirName={autopf}\Uplink
DefaultGroupName=Uplink
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
OutputDir={#OutputDir}
OutputBaseFilename={#OutputBaseFilename}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\uplink.exe
ChangesEnvironment=yes
#ifdef AppIconFile
SetupIconFile={#AppIconFile}
#endif

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
#if FileExists(CompilerPath + "Languages\Italian.isl")
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"
#endif
#if FileExists(CompilerPath + "Languages\Danish.isl")
Name: "danish"; MessagesFile: "compiler:Languages\Danish.isl"
#endif

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "addtopath"; Description: "Add uplink-cli to PATH"; GroupDescription: "Command line:"

[Files]
Source: "{#StagingDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Uplink"; Filename: "{app}\uplink.exe"
Name: "{autodesktop}\Uplink"; Filename: "{app}\uplink.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\uplink.exe"; Description: "{cm:LaunchProgram,Uplink}"; Flags: nowait postinstall skipifsilent

[Registry]
Root: HKA; Subkey: "Environment"; ValueType: expandsz; ValueName: "Path"; ValueData: "{olddata};{app}"; Check: NeedsAddPath('{app}'); Tasks: addtopath

[Code]
function NeedsAddPath(Param: string): boolean;
var
  OrigPath: string;
begin
  if not RegQueryStringValue(HKEY_CURRENT_USER, 'Environment', 'Path', OrigPath) then
  begin
    if not RegQueryStringValue(HKEY_LOCAL_MACHINE, 'SYSTEM\CurrentControlSet\Control\Session Manager\Environment', 'Path', OrigPath) then
    begin
      Result := True;
      exit;
    end;
  end;
  Result := Pos(';' + Uppercase(ExpandConstant(Param)) + ';', ';' + Uppercase(OrigPath) + ';') = 0;
end;
