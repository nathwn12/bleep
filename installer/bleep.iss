#include "..\generated\installer.inc.iss"

; GENERATED identity values come from ..\generated\installer.inc.iss.
; Build (never run the produced setup interactively in CI):
;   ISCC /DPayloadDir=<dir with gui/cli exe> installer\bleep.iss
;   ISCC /DPayloadDir=..\build /O<temp-out> installer\bleep.iss
; Optional override: /DSetupIconFile=<path to .ico>
;
; Windows 10/11 x64 only; identity values are never hardcoded here.


#ifndef PayloadDir
  #define PayloadDir "..\build"
#endif
#ifndef SetupIconFile
  #define SetupIconFile SetupIcon
#endif
#define ProductLower Lowercase(AppName)

[Setup]
AppId={#AppId}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
VersionInfoVersion={#VersionInfoVersion}
AppPublisher={#AppPublisher}
AppMutex={#AppMutex}
MinVersion={#AppMinVersion}
ArchitecturesAllowed={#AppArchitectures}
ArchitecturesInstallIn64BitMode=x64os
PrivilegesRequired=admin
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
SetupIconFile={#SetupIconFile}
UninstallDisplayIcon={app}\{#GuiExe}
OutputBaseFilename={#ProductLower}-setup

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "{#PayloadDir}\{#GuiExe}"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#PayloadDir}\{#CliExe}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\{#GuiExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#GuiExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#GuiExe}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent

[Code]
// Uninstall-time optional in-depth leftover scan for {#AppName}'s own installation.
//  Inno Setup 6 does not allow CreateCustomPage in the uninstaller, so the
//  opt-in options and review steps use CreateCustomForm + ShowModal.
//
//  Scans: remaining files under {app} (only {#GuiExe} and {#CliExe} start
//  checked); Desktop/Start Menu/Startup shortcuts pointing into {app}, both
//  in common roots and in loaded user profile roots; HKLM {#RegKey} and every
//  loaded user SID's HKEY_USERS\<SID>\{#RegKey} values and subkeys; Run values
//  pointing to {app}\{#GuiExe} in HKLM and every loaded user SID hive.
//  The Recovery subtree is protected in EVERY hive.
//
//  Nothing is deleted without explicit user confirmation. Verified matches are
//  checked by default; uncertain items (other files/directories under {app},
//  registry subkeys that may hold state) start unchecked. Unchecked items are
//  NEVER deleted, including in forced mode. Forced removal applies only to
//  checked items, has its own confirmation, and schedules locked files via
//  RestartReplace.

function SetFileAttributesW(lpFileName: String; dwFileAttributes: LongWord): Integer;
  external 'SetFileAttributesW@kernel32.dll stdcall';
function GetFileAttributesW(lpFileName: String): LongWord;
  external 'GetFileAttributesW@kernel32.dll stdcall';

const
  LEFT_FILE = 0;
  LEFT_REGVALUE = 1;
  LEFT_REGKEY = 2;
  LEFT_SHORTCUT = 3;
  LEFT_DIR = 4;
  LEFT_MAX_ITEMS = 4000;
  LEFT_MAX_DEPTH = 8;
  INVALID_FILE_ATTRIBUTES = $FFFFFFFF;

var
  LeftPath: array of String;
  LeftKind: array of Integer;
  LeftSafe: array of Boolean;
  LeftRoot: array of Integer;
  LeftRegSub: array of String;
  LeftRegVal: array of String;
  LeftLabel: array of String;
  LeftCount: Integer;
  AllowForce: Boolean;
  ReviewListBox: TNewCheckListBox;
  ReviewDeleteButton: TNewButton;
  ReviewForceButton: TNewButton;

function LeftUnderApp(const Target, AppDir: String): Boolean;
var
  L: Integer;
begin
  Result := False;
  L := Length(AppDir);
  if (Target = '') or (L = 0) or (Length(Target) < L) then Exit;
  if CompareText(Copy(Target, 1, L), AppDir) <> 0 then Exit;
  Result := (Length(Target) = L) or (Target[L + 1] = '\');
end;

function IsRecoveryPath(const Sub: String): Boolean;
var
  Prefix: String;
  I, PLen: Integer;
begin
  Result := False;
  Prefix := '{#RegKey}' + '\Recovery';
  PLen := Length(Prefix);
  for I := 1 to Length(Sub) - PLen + 1 do
    if CompareText(Copy(Sub, I, PLen), Prefix) = 0 then
      if ((I = 1) or (Sub[I - 1] = '\')) and
         ((I + PLen - 1 = Length(Sub)) or (Sub[I + PLen] = '\')) then begin
        Result := True;
        Exit;
      end;
end;

function LeftHasPath(const Path: String): Boolean;
var
  I: Integer;
begin
  Result := False;
  for I := 0 to LeftCount - 1 do
    if CompareText(LeftPath[I], Path) = 0 then begin
      Result := True;
      Exit;
    end;
end;

procedure AddLeft(const Path, DisplayLabel, RegSub, RegVal: String;
  Root, Kind: Integer; Safe: Boolean);
var
  N: Integer;
begin
  if (LeftCount >= LEFT_MAX_ITEMS) or LeftHasPath(Path) then Exit;
  N := LeftCount;
  SetArrayLength(LeftPath, N + 1);
  SetArrayLength(LeftKind, N + 1);
  SetArrayLength(LeftSafe, N + 1);
  SetArrayLength(LeftRoot, N + 1);
  SetArrayLength(LeftRegSub, N + 1);
  SetArrayLength(LeftRegVal, N + 1);
  SetArrayLength(LeftLabel, N + 1);
  LeftPath[N] := Path;
  LeftKind[N] := Kind;
  LeftSafe[N] := Safe;
  LeftRoot[N] := Root;
  LeftRegSub[N] := RegSub;
  LeftRegVal[N] := RegVal;
  LeftLabel[N] := DisplayLabel;
  LeftCount := N + 1;
end;

procedure AddLeftFs(const Path, DisplayLabel: String; Kind: Integer; Safe: Boolean);
begin
  AddLeft(Path, DisplayLabel, '', '', 0, Kind, Safe);
end;

procedure AddLeftReg(const Path, DisplayLabel, RegSub, RegVal: String;
  Root, Kind: Integer; Safe: Boolean);
begin
  AddLeft(Path, DisplayLabel, RegSub, RegVal, Root, Kind, Safe);
end;

function TryExpand(const Constant: String): String;
begin
  try
    Result := ExpandConstant(Constant);
  except
    Result := '';
  end;
end;

procedure ScanAppDir(const Dir: String; Depth: Integer);
var
  FindRec: TFindRec;
  Full, Name: String;
begin
  if Depth > LEFT_MAX_DEPTH then Exit;
  if not FindFirst(Dir + '\*', FindRec) then Exit;
  try
    repeat
      Name := FindRec.Name;
      if (Name = '.') or (Name = '..') then Continue;
      if (FindRec.Attributes and FILE_ATTRIBUTE_REPARSE_POINT) <> 0 then Continue;
      Full := Dir + '\' + Name;
      if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
        // Directories may contain user data: list unchecked, never delete blindly.
        AddLeftFs(Full, 'directory (possible user data)', LEFT_DIR, False);
        ScanAppDir(Full, Depth + 1);
      end else begin
        // Inno Setup owns its own unins***.exe/dat/msg files.
        if (CompareText(Copy(Name, 1, 5), 'unins') = 0) and
           ((CompareText(ExtractFileExt(Name), '.exe') = 0) or
            (CompareText(ExtractFileExt(Name), '.dat') = 0) or
            (CompareText(ExtractFileExt(Name), '.msg') = 0)) then Continue;
        // Only the two installed executables are verified app-owned files.
        // Any other file may be user configuration or documents: unchecked.
        if (CompareText(Name, '{#GuiExe}') = 0) or
           (CompareText(Name, '{#CliExe}') = 0) then
          AddLeftFs(Full, 'installed executable', LEFT_FILE, True)
        else
          AddLeftFs(Full, 'uncertain file (possible user data)', LEFT_FILE, False);
      end;
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
end;

procedure ScanShortcutDir(const Dir, AppDir, UserTag: String; Wsh: Variant);
var
  FindRec: TFindRec;
  Full, Target: String;
  Link: Variant;
begin
  if (Dir = '') or (not DirExists(Dir)) then Exit;
  if not FindFirst(Dir + '\*', FindRec) then Exit;
  try
    repeat
      if (FindRec.Name = '.') or (FindRec.Name = '..') then Continue;
      if (FindRec.Attributes and FILE_ATTRIBUTE_REPARSE_POINT) <> 0 then Continue;
      Full := Dir + '\' + FindRec.Name;
      if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
        ScanShortcutDir(Full, AppDir, UserTag, Wsh);
        Continue;
      end;
      if CompareText(ExtractFileExt(Full), '.lnk') <> 0 then Continue;
      Target := '';
      try
        Link := Wsh.CreateShortcut(Full);
        Target := Link.TargetPath;
      except
        Continue;
      end;
      if LeftUnderApp(Target, AppDir) then
        AddLeftFs(Full, 'shortcut into {app}' + UserTag, LEFT_SHORTCUT, True);
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
end;

procedure ScanProfileShortcuts(const ProfileDir, AppDir, UserTag: String; Wsh: Variant);
begin
  if ProfileDir = '' then Exit;
  ScanShortcutDir(ProfileDir + '\Desktop', AppDir, UserTag, Wsh);
  ScanShortcutDir(ProfileDir + '\AppData\Roaming\Microsoft\Windows\Start Menu\Programs',
    AppDir, UserTag, Wsh);
end;

procedure ScanRegHiveAt(Root: Integer; const HivePath, HiveLabel: String);
var
  Names: TArrayOfString;
  I, N: Integer;
  Sub, RegSub, Display: String;
begin
  RegSub := '{#RegKey}';
  if HivePath <> '' then RegSub := HivePath + '\' + RegSub;
  Display := HiveLabel + '\{#RegKey}';
  if RegGetValueNames(Root, RegSub, Names) then begin
    N := GetArrayLength(Names);
    for I := 0 to N - 1 do
      // Values directly under {#RegKey} belong to {#AppName} itself.
      AddLeftReg(Display + '\' + Names[I] + ' [value]',
        'registry value', RegSub, Names[I], Root, LEFT_REGVALUE, True);
  end;
  if RegGetSubkeyNames(Root, RegSub, Names) then begin
    N := GetArrayLength(Names);
    for I := 0 to N - 1 do begin
      Sub := Names[I];
      // Recovery records are never scanned for deletion in any hive.
      if CompareText(Sub, 'Recovery') = 0 then Continue;
      // Subkeys can hold restart/pending or user state: list unchecked.
      AddLeftReg(Display + '\' + Sub,
        'registry subkey (uncertain state)', RegSub + '\' + Sub, '',
        Root, LEFT_REGKEY, False);
    end;
  end;
end;

procedure ScanRunValuesAt(Root: Integer; const HivePath, HiveLabel, GuiPath: String);
var
  Names: TArrayOfString;
  I, N: Integer;
  RunSub, Display, Val, Target: String;
begin
  RunSub := 'Software\Microsoft\Windows\CurrentVersion\Run';
  if HivePath <> '' then RunSub := HivePath + '\' + RunSub;
  Display := HiveLabel + '\Software\Microsoft\Windows\CurrentVersion\Run';
  if not RegGetValueNames(Root, RunSub, Names) then Exit;
  N := GetArrayLength(Names);
  for I := 0 to N - 1 do begin
    Val := Names[I];
    if not RegQueryStringValue(Root, RunSub, Val, Target) then Continue;
    if (CompareText(Target, GuiPath) = 0) or
       ((Length(Target) > Length(GuiPath)) and
        (Target[Length(GuiPath) + 1] = ' ') and
        (CompareText(Copy(Target, 1, Length(GuiPath)), GuiPath) = 0)) then
      AddLeftReg(Display + '\' + Val + ' [value]',
        'Run entry targeting installed executable', RunSub, Val,
        Root, LEFT_REGVALUE, True);
  end;
end;

procedure CollectLeftovers;
var
  AppDir, GuiPath, SID, ProfilePath, UserName, UserTag, HiveLabel: String;
  SIDs: TArrayOfString;
  I, N: Integer;
  Wsh: Variant;
  HaveWsh: Boolean;
begin
  SetArrayLength(LeftPath, 0);
  SetArrayLength(LeftKind, 0);
  SetArrayLength(LeftSafe, 0);
  SetArrayLength(LeftRoot, 0);
  SetArrayLength(LeftRegSub, 0);
  SetArrayLength(LeftRegVal, 0);
  SetArrayLength(LeftLabel, 0);
  LeftCount := 0;
  AppDir := ExpandConstant('{app}');
  GuiPath := ExpandConstant('{app}\{#GuiExe}');

  // (a) remaining files under {app}
  if DirExists(AppDir) then ScanAppDir(AppDir, 0);

  // (b) common Desktop / Start Menu / Startup shortcuts targeting {app}
  HaveWsh := False;
  try
    Wsh := CreateOleObject('WScript.Shell');
    HaveWsh := True;
  except
    // Shell COM unavailable: shortcuts are simply skipped, never guessed.
  end;
  if HaveWsh then begin
    ScanShortcutDir(TryExpand('{autodesktop}'), AppDir, '', Wsh);
    ScanShortcutDir(TryExpand('{commondesktop}'), AppDir, '', Wsh);
    ScanShortcutDir(TryExpand('{autoprograms}'), AppDir, '', Wsh);
    ScanShortcutDir(TryExpand('{commonprograms}'), AppDir, '', Wsh);
    ScanShortcutDir(TryExpand('{userstartup}'), AppDir, '', Wsh);
    ScanShortcutDir(TryExpand('{commonstartup}'), AppDir, '', Wsh);
  end;

  // (c) HKLM and every loaded user SID under HKEY_USERS. PrivilegesRequired=admin
  //     makes HKCU point at the elevating admin, not the everyday user, so the
  //     user hives are enumerated explicitly and labeled with SID/user.
  ScanRegHiveAt(HKEY_LOCAL_MACHINE, '', 'HKLM');
  ScanRunValuesAt(HKEY_LOCAL_MACHINE, '', 'HKLM', GuiPath);
  if RegGetSubkeyNames(HKEY_USERS, '', SIDs) then begin
    N := GetArrayLength(SIDs);
    for I := 0 to N - 1 do begin
      SID := SIDs[I];
      if SID = '.DEFAULT' then Continue;
      if Copy(SID, Length(SID) - 7, 8) = '_Classes' then Continue;
      UserName := '';
      ProfilePath := '';
      RegQueryStringValue(HKEY_USERS, SID + '\Volatile Environment',
        'USERNAME', UserName);
      RegQueryStringValue(HKEY_USERS, SID + '\Volatile Environment',
        'USERPROFILE', ProfilePath);
      if ProfilePath = '' then
        RegQueryStringValue(HKEY_LOCAL_MACHINE,
          'SOFTWARE\Microsoft\Windows NT\CurrentVersion\ProfileList\' + SID,
          'ProfileImagePath', ProfilePath);
      if (UserName = '') and (ProfilePath <> '') then
        UserName := ExtractFileName(ProfilePath);
      UserTag := '';
      HiveLabel := 'HKU\' + SID;
      if UserName <> '' then begin
        UserTag := ' [' + UserName + ']';
        HiveLabel := HiveLabel + UserTag;
      end;
      ScanRegHiveAt(HKEY_USERS, SID, HiveLabel);
      ScanRunValuesAt(HKEY_USERS, SID, HiveLabel, GuiPath);
      // (d) per-user profile Desktop and Start Menu shortcut roots
      if HaveWsh then ScanProfileShortcuts(ProfilePath, AppDir, UserTag, Wsh);
    end;
  end;
end;

procedure RemoveLeftover(Index: Integer; Force: Boolean; var Deleted, Scheduled, Skipped: Integer);
var
  Path, Val: String;
  Root: Integer;
  SavedAttr: LongWord;
  HadAttr: Boolean;
begin
  Path := LeftPath[Index];
  try
    case LeftKind[Index] of
      LEFT_FILE, LEFT_SHORTCUT, LEFT_DIR: begin
        HadAttr := False;
        SavedAttr := 0;
        if FileExists(Path) then begin
          SavedAttr := GetFileAttributesW(Path);
          HadAttr := SavedAttr <> INVALID_FILE_ATTRIBUTES;
          if HadAttr then SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
          if DeleteFile(Path) then begin
            Inc(Deleted);
            Exit;
          end;
          // Locked and force-selected: schedule on restart while writable;
          // restore attributes only if neither deletion path succeeds.
          if Force then begin
            try
              RestartReplace(Path, '');
              Inc(Scheduled);
              Exit;
            except
            end;
          end;
          if HadAttr then SetFileAttributesW(Path, SavedAttr);
          Inc(Skipped);
          Exit;
        end else if DirExists(Path) then begin
          if RemoveDir(Path) then begin
            Inc(Deleted);
            Exit;
          end;
          Inc(Skipped);
          Exit;
        end else begin
          Inc(Skipped);
          Exit;
        end;
      end;
      LEFT_REGVALUE, LEFT_REGKEY: begin
        // Never touch the Recovery subtree or the {#RegKey} parent itself, in any hive.
        if IsRecoveryPath(LeftRegSub[Index]) then begin Inc(Skipped); Exit; end;
        Root := LeftRoot[Index];
        if LeftKind[Index] = LEFT_REGVALUE then begin
          Val := LeftRegVal[Index];
          if RegDeleteValue(Root, LeftRegSub[Index], Val) then Inc(Deleted) else Inc(Skipped);
        end else begin
          if RegDeleteKeyIncludingSubkeys(Root, LeftRegSub[Index]) then Inc(Deleted) else Inc(Skipped);
        end;
      end;
    end;
  except
    Inc(Skipped);
  end;
end;

procedure ApplyDeletion(CheckList: TNewCheckListBox; ForceSelected: Boolean);
var
  I, Deleted, Scheduled, Skipped: Integer;
  Msg: String;
begin
  Deleted := 0;
  Scheduled := 0;
  Skipped := 0;
  // Files, shortcuts and registry entries first; then directories deepest-first
  // so a checked empty folder is removed after its checked children.
  for I := 0 to LeftCount - 1 do
    if CheckList.Checked[I] and (LeftKind[I] <> LEFT_DIR) then
      RemoveLeftover(I, AllowForce and ForceSelected, Deleted, Scheduled, Skipped);
  I := LeftCount - 1;
  while I >= 0 do begin
    if CheckList.Checked[I] and (LeftKind[I] = LEFT_DIR) then
      RemoveLeftover(I, False, Deleted, Scheduled, Skipped);
    I := I - 1;
  end;

  Msg := 'Leftover cleanup finished.' #13#10 #13#10 +
    'Deleted now: ' + IntToStr(Deleted) + #13#10 +
    'Scheduled for deletion on restart: ' + IntToStr(Scheduled) + #13#10 +
    'Skipped or still locked: ' + IntToStr(Skipped) + #13#10 #13#10 +
    'Protected and never touched:' #13#10 +
    '  {#RegKey}\Recovery in every hive (recovery records)' #13#10 +
    '  All unchecked items (possible user data or state)';
  MsgBox(Msg, mbInformation, MB_OK);
end;

function CountChecked(CheckList: TNewCheckListBox): Integer;
var
  I, N: Integer;
begin
  N := 0;
  for I := 0 to LeftCount - 1 do
    if CheckList.Checked[I] then Inc(N);
  Result := N;
end;

procedure ReviewListClick(Sender: TObject);
var
  N: Integer;
begin
  // Checkbox toggles and list clicks refresh the explicit "Delete selected (N)" label.
  if (ReviewListBox <> nil) and (ReviewDeleteButton <> nil) then begin
    N := CountChecked(ReviewListBox);
    ReviewDeleteButton.Caption := 'Delete selected (' + IntToStr(N) + ')';
    if ReviewForceButton <> nil then
      ReviewForceButton.Caption := 'Force selected (' + IntToStr(N) + ') (restart)';
  end;
end;

procedure RunLeftoverCleanup;
var
  OptForm, ReviewForm: TSetupForm;
  ScanCheck, ForceCheck, ReviewForceCheck: TNewCheckBox;
  CountLabel: TNewStaticText;
  List: TNewCheckListBox;
  BtnDelete, BtnForce, BtnCancel: TNewButton;
  I, SafeCount, Res: Integer;
  ConfirmMsg: String;
  SafeMatches, UncertainMatches: Integer;
begin
  LeftCount := 0;
  AllowForce := False;

  OptForm := CreateCustomForm(460, 165, False, False);
  try
    OptForm.Caption := '{#AppName} uninstall - optional leftover scan';
    ScanCheck := TNewCheckBox.Create(OptForm);
    ScanCheck.Parent := OptForm;
    ScanCheck.Left := ScaleX(20);
    ScanCheck.Top := ScaleY(18);
    ScanCheck.Width := ScaleX(420);
    ScanCheck.Caption := 'Scan for leftover files, shortcuts and registry entries';
    ScanCheck.Checked := True;

    ForceCheck := TNewCheckBox.Create(OptForm);
    ForceCheck.Parent := OptForm;
    ForceCheck.Left := ScaleX(20);
    ForceCheck.Top := ScaleY(52);
    ForceCheck.Width := ScaleX(420);
    ForceCheck.Caption := 'Allow forced batch removal for locked files (checked items only)';

    CountLabel := TNewStaticText.Create(OptForm);
    CountLabel.Parent := OptForm;
    CountLabel.Left := ScaleX(20);
    CountLabel.Top := ScaleY(88);
    CountLabel.Width := ScaleX(420);
    CountLabel.Caption := 'Optional: skipping leaves untouched leftovers on this PC. Unchecked items are never deleted.';

    BtnDelete := TNewButton.Create(OptForm);
    BtnDelete.Parent := OptForm;
    BtnDelete.Left := ScaleX(250);
    BtnDelete.Top := ScaleY(120);
    BtnDelete.Width := ScaleX(90);
    BtnDelete.Caption := 'Scan';
    BtnDelete.ModalResult := mrOk;

    BtnCancel := TNewButton.Create(OptForm);
    BtnCancel.Parent := OptForm;
    BtnCancel.Left := ScaleX(350);
    BtnCancel.Top := ScaleY(120);
    BtnCancel.Width := ScaleX(90);
    BtnCancel.Caption := 'Skip';
    BtnCancel.ModalResult := mrCancel;

    Res := OptForm.ShowModal();
    if (Res <> mrOk) or (not ScanCheck.Checked) then begin
      MsgBox('Leftover scan skipped. No leftover files, shortcuts or registry entries were removed.',
        mbInformation, MB_OK);
      Exit;
    end;
    AllowForce := ForceCheck.Checked;
  finally
    OptForm.Free;
  end;

  CollectLeftovers;
  SafeMatches := 0;
  UncertainMatches := 0;
  for I := 0 to LeftCount - 1 do begin
    if LeftSafe[I] then Inc(SafeMatches) else Inc(UncertainMatches);
  end;

  if LeftCount = 0 then begin
    MsgBox('No leftover files, shortcuts or registry entries were found.' #13#10 #13#10 +
      'Protected and never touched: {#RegKey}\Recovery in every hive (recovery records).',
      mbInformation, MB_OK);
    Exit;
  end;

  ReviewForm := CreateCustomForm(640, 440, False, False);
  try
    ReviewForm.Caption := '{#AppName} uninstall - review leftovers';
    CountLabel := TNewStaticText.Create(ReviewForm);
    CountLabel.Parent := ReviewForm;
    CountLabel.Left := ScaleX(16);
    CountLabel.Top := ScaleY(12);
    CountLabel.Width := ScaleX(608);
    CountLabel.Caption := 'Found ' + IntToStr(LeftCount) + ' items: ' +
      IntToStr(SafeMatches) + ' verified (checked), ' +
      IntToStr(UncertainMatches) + ' uncertain (unchecked).' #13#10 +
      'Unchecked items are NEVER deleted. Protected: {#RegKey}\Recovery in every hive.';

    List := TNewCheckListBox.Create(ReviewForm);
    List.Parent := ReviewForm;
    List.Left := ScaleX(16);
    List.Top := ScaleY(58);
    List.Width := ScaleX(608);
    List.Height := ScaleY(290);
    List.Flat := True;
    List.OnClick := @ReviewListClick;
    List.OnClickCheck := @ReviewListClick;
    ReviewListBox := List;

    for I := 0 to LeftCount - 1 do
      List.AddCheckBox(LeftPath[I], LeftLabel[I], 0, LeftSafe[I], True, False, False, nil);

    ReviewForceCheck := TNewCheckBox.Create(ReviewForm);
    ReviewForceCheck.Parent := ReviewForm;
    ReviewForceCheck.Left := ScaleX(16);
    ReviewForceCheck.Top := ScaleY(358);
    ReviewForceCheck.Width := ScaleX(608);
    ReviewForceCheck.Caption := 'Force selected items (schedule locked files for deletion on restart; unchecked items stay protected)';
    ReviewForceCheck.Enabled := AllowForce;
    ReviewForceCheck.Checked := False;

    BtnDelete := TNewButton.Create(ReviewForm);
    BtnDelete.Parent := ReviewForm;
    BtnDelete.Left := ScaleX(360);
    BtnDelete.Top := ScaleY(392);
    BtnDelete.Width := ScaleX(130);
    BtnDelete.Caption := 'Delete selected (' + IntToStr(SafeMatches) + ')';
    ReviewDeleteButton := BtnDelete;
    BtnDelete.ModalResult := mrOk;

    BtnForce := TNewButton.Create(ReviewForm);
    BtnForce.Parent := ReviewForm;
    BtnForce.Left := ScaleX(495);
    BtnForce.Top := ScaleY(392);
    BtnForce.Width := ScaleX(130);
    BtnForce.Caption := 'Force selected (' + IntToStr(SafeMatches) + ') (restart)';
    BtnForce.Enabled := AllowForce;
    BtnForce.ModalResult := mrYes;
    ReviewForceButton := BtnForce;

    BtnCancel := TNewButton.Create(ReviewForm);
    BtnCancel.Parent := ReviewForm;
    BtnCancel.Left := ScaleX(215);
    BtnCancel.Top := ScaleY(392);
    BtnCancel.Width := ScaleX(135);
    BtnCancel.Caption := 'Cancel';
    BtnCancel.ModalResult := mrCancel;

    Res := ReviewForm.ShowModal();
    if Res = mrOk then begin
      SafeCount := CountChecked(List);
      if SafeCount = 0 then begin
        MsgBox('Nothing selected. No leftovers were removed.', mbInformation, MB_OK);
        Exit;
      end;
      if ReviewForceCheck.Checked then
        ConfirmMsg := 'Force-delete selected (' + IntToStr(SafeCount) + ') leftover items?' #13#10 +
          'Locked files will be scheduled for deletion on the next Windows restart.' #13#10 +
          'Unchecked items are NEVER removed.' #13#10 +
          'Protected {#RegKey}\Recovery records in every hive will not be deleted.'
      else
        ConfirmMsg := 'Delete selected (' + IntToStr(SafeCount) + ') leftover items?' #13#10 +
          'Unchecked items are NEVER removed.' #13#10 +
          'Protected {#RegKey}\Recovery records in every hive will not be deleted.';
      if MsgBox(ConfirmMsg, mbConfirmation, MB_YESNO) = IDYES then
        ApplyDeletion(List, ReviewForceCheck.Checked)
      else
        MsgBox('Deletion cancelled. No leftovers were removed.', mbInformation, MB_OK);
    end else if Res = mrYes then begin
      SafeCount := CountChecked(List);
      if SafeCount = 0 then begin
        MsgBox('Nothing selected. No leftovers were removed.', mbInformation, MB_OK);
        Exit;
      end;
      if MsgBox('Force-selected (' + IntToStr(SafeCount) + ') leftover items?' #13#10 #13#10 +
          'Locked files will be scheduled for deletion on the next Windows restart.' #13#10 +
          'Unchecked items are NEVER removed (possible user data or state).' #13#10 +
          'Protected {#RegKey}\Recovery records in every hive will not be deleted.',
          mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        ApplyDeletion(List, True)
      else
        MsgBox('Forced removal cancelled. No leftovers were removed.', mbInformation, MB_OK);
    end else
      MsgBox('Leftover cleanup cancelled. No leftovers were removed.', mbInformation, MB_OK);
  finally
    ReviewListBox := nil;
    ReviewDeleteButton := nil;
    ReviewForceButton := nil;
    ReviewForm.Free;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RunLeftoverCleanup;
end;