; NPClientBridge installer (Inno Setup 7).
; Build with build-installer.cmd. Output goes to dist\.
;
; The proxy DLL is staged in {app}\bin and then swapped into the TrackIR5
; folder by the [Code] section, so the genuine NaturalPoint DLL is backed up
; and restored by our own logic rather than Inno's file tracking.
; NPClientBridge-Reapply.exe (src\Reapply.cpp) repeats the same swap after a
; TrackIR update restores the original DLL.

#define AppName      "NPClientBridge"
#define AppVersion   GetVersionNumbersString(AddBackslash(SourcePath) + "..\bin\NPClient64.dll")
#define AppPublisher "Phillip M. Chimbolo"
#define AppURL       "https://github.com/pchimbolo/NPClientBridge"
#define ReapplyExe   "NPClientBridge-Reapply.exe"

[Setup]
AppId={{6B0E5C1A-3F7D-4E2B-9A4C-8D1F2E7B5C30}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher={#AppPublisher}
AppCopyright=Copyright (c) 2026 {#AppPublisher}
AppPublisherURL={#AppURL}
AppSupportURL={#AppURL}
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} Setup
DefaultDirName={autopf}\{#AppName}
DisableDirPage=yes
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
LicenseFile=..\LICENSE
InfoBeforeFile=AntivirusNotice.txt
OutputDir=..\dist
OutputBaseFilename={#AppName}-Setup-{#AppVersion}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName={#AppName} (TrackIR Reconnect Proxy)
CloseApplications=no

[Files]
Source: "..\bin\NPClient64.dll"; DestDir: "{app}\bin"; Flags: ignoreversion
Source: "..\bin\{#ReapplyExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "AntivirusNotice.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\NPClientBridge.ini"; DestDir: "{commonappdata}\{#AppName}"; Flags: onlyifdoesntexist

[Dirs]
Name: "{commonappdata}\{#AppName}"; Permissions: users-modify

[Icons]
Name: "{group}\Re-Apply After TrackIR Update"; Filename: "{app}\{#ReapplyExe}"
Name: "{group}\Open Config And Log Folder"; Filename: "{commonappdata}\{#AppName}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"

[UninstallDelete]
Type: files; Name: "{app}\install.ini"
Type: filesandordirs; Name: "{commonappdata}\{#AppName}"

[Code]
const
  ProxyName = 'NPClient64.dll';
  RealName  = 'NPClient64_NP.dll';

var
  TrackIRDir: String;

{ The proxy's version resource contains "NPClientBridge" in UTF-16.
  Any NPClient64.dll without it is treated as the genuine NaturalPoint DLL. }
function IsOurProxy(const Path: String): Boolean;
var
  Data, Marker: AnsiString;
  Name: String;
  I: Integer;
begin
  Result := False;
  Name := 'NPClientBridge';
  Marker := '';
  for I := 1 to Length(Name) do
    Marker := Marker + Chr(Ord(Name[I])) + #0;
  if LoadStringFromFile(Path, Data) then
    Result := Pos(Marker, Data) > 0;
end;

function IsGenuine(const Path: String): Boolean;
begin
  Result := FileExists(Path) and not IsOurProxy(Path);
end;

function DefaultTrackIRDir: String;
begin
  Result := ExpandConstant('{commonpf32}\TrackIR5');
end;

{ TrackIR records its folder here. opentrack writes the same key, so the
  path only counts if TrackIR5.exe is actually in it. }
function FindTrackIRDir(var RegPointsElsewhere: Boolean): String;
var
  RegPath: String;
begin
  Result := '';
  RegPointsElsewhere := False;
  if RegQueryStringValue(HKCU, 'Software\NaturalPoint\NATURALPOINT\NPClient Location', 'Path', RegPath) then
  begin
    RegPath := RemoveBackslashUnlessRoot(RegPath);
    if FileExists(AddBackslash(RegPath) + 'TrackIR5.exe') then
    begin
      Result := RegPath;
      Exit;
    end;
    RegPointsElsewhere := True;
  end;
  if FileExists(AddBackslash(DefaultTrackIRDir) + 'TrackIR5.exe') then
    Result := DefaultTrackIRDir;
end;

{ A DLL loaded by a running game cannot be opened for exclusive write.
  Read-only probe: nothing is renamed or changed. }
function IsFileLocked(const Path: String): Boolean;
var
  S: TFileStream;
begin
  Result := False;
  if not FileExists(Path) then Exit;
  try
    S := TFileStream.Create(Path, fmOpenReadWrite or fmShareExclusive);
    S.Free;
  except
    Result := True;
  end;
end;

function InitializeSetup: Boolean;
var
  Elsewhere: Boolean;
begin
  Result := True;
  TrackIRDir := FindTrackIRDir(Elsewhere);
  if TrackIRDir = '' then
  begin
    SuppressibleMsgBox('TrackIR5 Was Not Found' + #13#10#13#10 +
      'NPClientBridge needs the NaturalPoint TrackIR5 software. Install TrackIR5, then run this setup again.',
      mbCriticalError, MB_OK, IDOK);
    Result := False;
    Exit;
  end;
  if Elsewhere then
    Result := SuppressibleMsgBox('Another Head Tracking Program Is Registered' + #13#10#13#10 +
      'Games are currently pointed at a different NPClient (often opentrack), not TrackIR5. ' +
      'NPClientBridge will be installed into ' + TrackIRDir + ', but it only takes effect once ' +
      'TrackIR5 is the registered program again (start TrackIR5 once to re-register it).' + #13#10#13#10 +
      'Continue anyway?', mbConfirmation, MB_YESNO, IDYES) = IDYES;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Proxy, Real: String;
begin
  Result := '';
  Proxy := AddBackslash(TrackIRDir) + ProxyName;
  Real  := AddBackslash(TrackIRDir) + RealName;
  if IsFileLocked(Proxy) then
    Result := 'NPClient64.dll is in use. Close the sim and any TrackIR games, then click Back and Next to try again.'
  else if not IsGenuine(Proxy) and not IsGenuine(Real) then
    Result := 'The original NaturalPoint NPClient64.dll was not found in ' + TrackIRDir +
      '. Reinstall TrackIR5, then run this setup again.';
end;

function SwapInProxy(var Error: String): Boolean;
var
  Proxy, Real, Staged: String;
begin
  Result := False;
  Proxy  := AddBackslash(TrackIRDir) + ProxyName;
  Real   := AddBackslash(TrackIRDir) + RealName;
  Staged := ExpandConstant('{app}\bin\') + ProxyName;

  { A genuine NPClient64.dll (fresh install, or a TrackIR update put it
    back) becomes the new backup. }
  if IsGenuine(Proxy) then
  begin
    if FileExists(Real) and not DeleteFile(Real) then
    begin
      Error := 'Could not replace the old backup ' + Real + '.';
      Exit;
    end;
    if not RenameFile(Proxy, Real) then
    begin
      Error := 'Could not back up the original DLL to ' + Real + '.';
      Exit;
    end;
  end;

  if not IsGenuine(Real) then
  begin
    Error := 'The original NaturalPoint DLL is missing from ' + TrackIRDir + '. Reinstall TrackIR5.';
    Exit;
  end;

  if not FileCopy(Staged, Proxy, False) then
  begin
    Error := 'Could not copy the proxy DLL into ' + TrackIRDir +
      '. If your antivirus quarantined it, restore it and run Re-Apply from the Start menu.';
    Exit;
  end;
  Result := True;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Error: String;
begin
  if CurStep <> ssPostInstall then Exit;

  SetIniString('Install', 'TrackIRDir', TrackIRDir, ExpandConstant('{app}\install.ini'));

  if not SwapInProxy(Error) then
    SuppressibleMsgBox('NPClientBridge Could Not Be Applied' + #13#10#13#10 + Error,
      mbCriticalError, MB_OK, IDOK);
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
var
  Dir, Proxy, Real: String;
begin
  if CurUninstallStep <> usUninstall then Exit;

  Dir := GetIniString('Install', 'TrackIRDir', DefaultTrackIRDir, ExpandConstant('{app}\install.ini'));
  Proxy := AddBackslash(Dir) + ProxyName;
  Real  := AddBackslash(Dir) + RealName;

  if IsGenuine(Proxy) then
  begin
    { A TrackIR update already restored the original; the backup is stale. }
    if FileExists(Real) then DeleteFile(Real);
    Exit;
  end;

  if IsGenuine(Real) then
  begin
    if (FileExists(Proxy) and not DeleteFile(Proxy)) or not RenameFile(Real, Proxy) then
      SuppressibleMsgBox('Could Not Restore The Original DLL' + #13#10#13#10 +
        'Close the sim and any TrackIR games, then rename ' + Real + ' to ' + ProxyName +
        ', or reinstall TrackIR5.', mbError, MB_OK, IDOK);
  end
  else if FileExists(Proxy) then
    SuppressibleMsgBox('Original DLL Not Found' + #13#10#13#10 +
      'The NaturalPoint backup ' + Real + ' is missing. Reinstall TrackIR5 to restore it.',
      mbError, MB_OK, IDOK);
end;
