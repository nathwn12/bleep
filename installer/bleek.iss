#include "..\generated\installer.inc.iss"

; GENERATED identity values come from ..\generated\installer.inc.iss.
; Build (never run the produced setup interactively in CI):
;   ISCC /DPayloadDir=<dir with gui/cli exe> installer\bleek.iss
;   ISCC /DPayloadDir=.. /O<temp-out> installer\bleek.iss
; Optional override: /DSetupIconFile=<path to .ico>
;
; Windows 10/11 x64 only; identity values are never hardcoded here.


#ifndef PayloadDir
  #define PayloadDir ".."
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
OutputBaseFilename={#ProductLower}-setup-{#AppVersion}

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
//  Scans: remaining files under {app}; Desktop/Start Menu/Startup shortcuts
//  pointing into {app}; HKCU/HKLM {#RegKey} values and subkeys except the
//  Recovery subtree (always protected); HKCU Run values pointing to
//  {app}\{#GuiExe}.
//
//  Nothing is deleted without explicit user confirmation. Verified matches are
//  checked by default; uncertain items (subdirectories that may hold user data,
//  registry subkeys carrying state) start unchecked. The review checkbox enables
//  forced restart deletion for selected items only; "Force remove all" forces all
//  listed items after its own separate confirmation. Both schedule locked files
//  via RestartReplace, and the Recovery subtree is always preserved.

function SetFileAttributesW(lpFileName: String; dwFileAttributes: LongWord): Integer;
  external 'SetFileAttributesW@kernel32.dll stdcall';

const
  LEFT_FILE = 0;
  LEFT_REGVALUE = 1;
  LEFT_REGKEY = 2;
  LEFT_SHORTCUT = 3;
  LEFT_MAX_ITEMS = 4000;
  LEFT_MAX_DEPTH = 8;

var
  LeftPath: array of String;
  LeftKind: array of Integer;
  LeftSafe: array of Boolean;
  LeftCount: Integer;
  AllowForce: Boolean;
  ReviewListBox: TNewCheckListBox;
  ReviewDeleteButton: TNewButton;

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

procedure AddLeft(const Path: String; Kind: Integer; Safe: Boolean);
var
  N: Integer;
begin
  if LeftCount >= LEFT_MAX_ITEMS then Exit;
  N := LeftCount;
  SetArrayLength(LeftPath, N + 1);
  SetArrayLength(LeftKind, N + 1);
  SetArrayLength(LeftSafe, N + 1);
  LeftPath[N] := Path;
  LeftKind[N] := Kind;
  LeftSafe[N] := Safe;
  LeftCount := N + 1;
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
        AddLeft(Full, LEFT_FILE, False);
        ScanAppDir(Full, Depth + 1);
      end else begin
        // Inno Setup owns its own unins***.exe/dat/msg files. 
        if (CompareText(Copy(Name, 1, 5), 'unins') = 0) and
           ((CompareText(ExtractFileExt(Name), '.exe') = 0) or
            (CompareText(ExtractFileExt(Name), '.dat') = 0) or
            (CompareText(ExtractFileExt(Name), '.msg') = 0)) then Continue;
        AddLeft(Full, LEFT_FILE, True);
      end;
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
end;

procedure ScanShortcutDir(const Dir, AppDir: String; Wsh: Variant);
var
  FindRec: TFindRec;
  Full, Target: String;
  Link: Variant;
begin
  if not DirExists(Dir) then Exit;
  if not FindFirst(Dir + '\*', FindRec) then Exit;
  try
    repeat
      if (FindRec.Name = '.') or (FindRec.Name = '..') then Continue;
      Full := Dir + '\' + FindRec.Name;
      if (FindRec.Attributes and FILE_ATTRIBUTE_DIRECTORY) <> 0 then begin
        ScanShortcutDir(Full, AppDir, Wsh);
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
        AddLeft(Full, LEFT_SHORTCUT, True);
    until not FindNext(FindRec);
  finally
    FindClose(FindRec);
  end;
end;

procedure ScanRegHive(RootKey: Integer; const HiveLabel: String);
var
  Names: TArrayOfString;
  I, N: Integer;
  Sub: String;
begin
  if RegGetValueNames(RootKey, '{#RegKey}', Names) then begin
    N := GetArrayLength(Names);
    for I := 0 to N - 1 do
      // Values directly under {#RegKey} belong to {#AppName} itself.
      AddLeft(HiveLabel + '\{#RegKey}\' + Names[I] + ' [value]', LEFT_REGVALUE, True);
  end;
  if RegGetSubkeyNames(RootKey, '{#RegKey}', Names) then begin
    N := GetArrayLength(Names);
    for I := 0 to N - 1 do begin
      Sub := Names[I];
      // Recovery records are never scanned for deletion. 
      if CompareText(Sub, 'Recovery') = 0 then Continue;
      // Subkeys can hold restart/pending state: list unchecked. 
      AddLeft(HiveLabel + '\{#RegKey}\' + Sub, LEFT_REGKEY, False);
    end;
  end;
end;

procedure ScanRunValues(const GuiPath: String);
var
  Names: TArrayOfString;
  I, N: Integer;
  Val, Target: String;
begin
  if not RegGetValueNames(HKEY_CURRENT_USER,
       'Software\Microsoft\Windows\CurrentVersion\Run', Names) then Exit;
  N := GetArrayLength(Names);
  for I := 0 to N - 1 do begin
    Val := Names[I];
    if not RegQueryStringValue(HKEY_CURRENT_USER,
         'Software\Microsoft\Windows\CurrentVersion\Run', Val, Target) then Continue;
    if (CompareText(Target, GuiPath) = 0) or
       ((Length(Target) > Length(GuiPath)) and
        (Target[Length(GuiPath) + 1] = ' ') and
        (CompareText(Copy(Target, 1, Length(GuiPath)), GuiPath) = 0)) then
      AddLeft('HKCU\Software\Microsoft\Windows\CurrentVersion\Run\' + Val +
        ' [value]', LEFT_REGVALUE, True);
  end;
end;

procedure CollectLeftovers;
var
  AppDir, GuiPath: String;
  Wsh: Variant;
begin
  SetArrayLength(LeftPath, 0);
  SetArrayLength(LeftKind, 0);
  SetArrayLength(LeftSafe, 0);
  LeftCount := 0;
  AppDir := ExpandConstant('{app}');
  GuiPath := ExpandConstant('{app}\{#GuiExe}');

  // (a) remaining files under {app}
  if DirExists(AppDir) then ScanAppDir(AppDir, 0);

  // (b) Desktop / Start Menu / Startup shortcuts targeting {app}
  try
    Wsh := CreateOleObject('WScript.Shell');
    ScanShortcutDir(ExpandConstant('//autodesktop'), AppDir, Wsh);
    ScanShortcutDir(ExpandConstant('//commondesktop'), AppDir, Wsh);
    ScanShortcutDir(ExpandConstant('//autoprograms'), AppDir, Wsh);
    ScanShortcutDir(ExpandConstant('//commonprograms'), AppDir, Wsh);
    ScanShortcutDir(ExpandConstant('//userstartup'), AppDir, Wsh);
    ScanShortcutDir(ExpandConstant('//commonstartup'), AppDir, Wsh);
  except
    // Shell COM unavailable: shortcuts are simply skipped, never guessed. 
  end;

  // (c) HKCU/HKLM {#RegKey}, always preserving Recovery
  ScanRegHive(HKEY_CURRENT_USER, 'HKCU');
  ScanRegHive(HKEY_LOCAL_MACHINE, 'HKLM');

  // (d) HKCU Run value pointing to {app}{#GuiExe}
  ScanRunValues(GuiPath);
end;

procedure RemoveLeftover(Index: Integer; Force: Boolean; var Deleted, Scheduled, Skipped: Integer);
var
  Path, HiveLabel, Sub, Val: String;
  Root: Integer;
  P: Integer;
begin
  Path := LeftPath[Index];
  try
    case LeftKind[Index] of
      LEFT_FILE, LEFT_SHORTCUT: begin
        if FileExists(Path) then begin
          SetFileAttributesW(Path, FILE_ATTRIBUTE_NORMAL);
          if DeleteFile(Path) then begin
            Inc(Deleted);
            Exit;
          end;
        end else if DirExists(Path) then begin
          if RemoveDir(Path) then begin
            Inc(Deleted);
            Exit;
          end;
        end else begin
          Inc(Skipped);
          Exit;
        end;
        if Force then begin
          if FileExists(Path) then begin
            try
              RestartReplace(Path, '');
              Inc(Scheduled);
              Exit;
            except
            end;
          end;
        end;
        Inc(Skipped);
      end;
      LEFT_REGVALUE, LEFT_REGKEY: begin
        // Never touch the Recovery subtree or the {#RegKey} parent itself.
        HiveLabel := Copy(Path, 1, 4);
        if HiveLabel = 'HKCU' then Root := HKEY_CURRENT_USER
        else if HiveLabel = 'HKLM' then Root := HKEY_LOCAL_MACHINE
        else begin Inc(Skipped); Exit; end;
        Sub := Copy(Path, 6, MaxInt);
        P := Length(Sub);
        while (P > 0) and (Sub[P] <> '\') do Dec(P);
        if LeftKind[Index] = LEFT_REGVALUE then begin
          Val := Copy(Sub, P + 1, MaxInt);
          Delete(Sub, P, MaxInt);
          Val := Copy(Val, 1, Length(Val) - 8); // strip ' [value]' 
          if CompareText(Sub, '{#RegKey}\Recovery') = 0 then begin Inc(Skipped); Exit; end;
          if RegDeleteValue(Root, Sub, Val) then Inc(Deleted) else Inc(Skipped);
        end else begin
          if (CompareText(Sub, '{#RegKey}\Recovery') = 0) or
             (CompareText(Copy(Sub, 1, Length('{#RegKey}\Recovery') + 1),
              '{#RegKey}\Recovery\') = 0) then begin Inc(Skipped); Exit; end;
          if RegDeleteKeyIncludingSubkeys(Root, Sub) then Inc(Deleted) else Inc(Skipped);
        end;
      end;
    end;
  except
    Inc(Skipped);
  end;
end;

procedure ApplyDeletion(CheckList: TNewCheckListBox; ForceAll, ForceSelected: Boolean);
var
  I, Deleted, Scheduled, Skipped: Integer;
  Msg: String;
begin
  Deleted := 0;
  Scheduled := 0;
  Skipped := 0;
  for I := 0 to LeftCount - 1 do
    if ForceAll or CheckList.Checked[I] then
      RemoveLeftover(I, ForceAll or (AllowForce and ForceSelected and CheckList.Checked[I]),
        Deleted, Scheduled, Skipped);

  Msg := 'Leftover cleanup finished.' #13#10 #13#10 +
    'Deleted now: ' + IntToStr(Deleted) + #13#10 +
    'Scheduled for deletion on restart: ' + IntToStr(Scheduled) + #13#10 +
    'Skipped or still locked: ' + IntToStr(Skipped) + #13#10 #13#10 +
    'Protected and never touched:' #13#10 +
    '  {#RegKey}\Recovery (recovery records)' #13#10 +
    '  Unchecked subdirectories and subkeys (possible user data or state)';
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
begin
  // Checkbox toggles and list clicks refresh the explicit "Delete selected (N)" label.
  if (ReviewListBox <> nil) and (ReviewDeleteButton <> nil) then
    ReviewDeleteButton.Caption := 'Delete selected (' + IntToStr(CountChecked(ReviewListBox)) + ')';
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
    ForceCheck.Caption := 'Include forced batch removal for locked files (delete on restart)';

    CountLabel := TNewStaticText.Create(OptForm);
    CountLabel.Parent := OptForm;
    CountLabel.Left := ScaleX(20);
    CountLabel.Top := ScaleY(88);
    CountLabel.Width := ScaleX(420);
    CountLabel.Caption := 'Optional: skipping leaves untouched leftovers on this PC.';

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
      'Protected and never touched: {#RegKey}\Recovery (recovery records).',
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
      'Protected: {#RegKey}\Recovery and unchecked user data / state.';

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

    for I := 0 to LeftCount - 1 do begin
      case LeftKind[I] of
        LEFT_FILE: List.AddCheckBox(LeftPath[I], 'remaining file/folder', 0, LeftSafe[I], True, False, False, nil);
        LEFT_SHORTCUT: List.AddCheckBox(LeftPath[I], 'shortcut into {app}', 0, LeftSafe[I], True, False, False, nil);
        LEFT_REGVALUE: List.AddCheckBox(LeftPath[I], 'registry value', 0, LeftSafe[I], True, False, False, nil);
        LEFT_REGKEY: List.AddCheckBox(LeftPath[I], 'registry subkey', 0, LeftSafe[I], True, False, False, nil);
      end;
    end;

    ReviewForceCheck := TNewCheckBox.Create(ReviewForm);
    ReviewForceCheck.Parent := ReviewForm;
    ReviewForceCheck.Left := ScaleX(16);
    ReviewForceCheck.Top := ScaleY(358);
    ReviewForceCheck.Width := ScaleX(608);
    ReviewForceCheck.Caption := 'Force selected items (schedule locked files for deletion on restart)';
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
    BtnForce.Caption := 'Force remove all';
    BtnForce.Enabled := AllowForce;
    BtnForce.ModalResult := mrYes;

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
          'Unchecked items are never removed.' #13#10 +
          'Protected {#RegKey}\Recovery records will not be deleted.'
      else
        ConfirmMsg := 'Delete selected (' + IntToStr(SafeCount) + ') leftover items?' #13#10 +
          'Protected {#RegKey}\Recovery records will not be deleted.';
      if MsgBox(ConfirmMsg, mbConfirmation, MB_YESNO) = IDYES then
        ApplyDeletion(List, False, ReviewForceCheck.Checked)
      else
        MsgBox('Deletion cancelled. No leftovers were removed.', mbInformation, MB_OK);
    end else if Res = mrYes then begin
      if MsgBox('Force remove all (' + IntToStr(LeftCount) + ') listed items?' #13#10 #13#10 +
          'Locked files will be scheduled for deletion on the next Windows restart.' #13#10 +
          'Protected {#RegKey}\Recovery records will still be preserved.',
          mbConfirmation, MB_YESNO or MB_DEFBUTTON2) = IDYES then
        ApplyDeletion(List, True, False)
      else
        MsgBox('Forced removal cancelled. No leftovers were removed.', mbInformation, MB_OK);
    end else
      MsgBox('Leftover cleanup cancelled. No leftovers were removed.', mbInformation, MB_OK);
  finally
    ReviewListBox := nil;
    ReviewDeleteButton := nil;
    ReviewForm.Free;
  end;
end;

procedure CurUninstallStepChanged(CurUninstallStep: TUninstallStep);
begin
  if CurUninstallStep = usPostUninstall then
    RunLeftoverCleanup;
end;
