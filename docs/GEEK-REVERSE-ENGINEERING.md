# Geek Uninstaller Force Removal — leanrea Reverse-Engineering Report

> **Historical research (superseded for Bleep 0.1.0).** The sampled checksum, size and addresses below concern third-party binaries, not Bleep 0.1.0. Observations and recommendations concern the sampled binary. See the [0.1.0 roadmap](ROADMAP.md) for Bleep’s implementation.

**Target:** `geek.exe` (Geek Uninstaller 1.6.1.x)
**Binary:** PE32 x86, 11,966,888 bytes, SHA-256 `0072B563000D8A0C58F3ED21911FECD1244F357A04C3BD7FF4A83115F98AE807`, image base `0x400000`, MSVC 14.44.35207, build time `2026-12-10 23:29:58`.
**Method:** leanrea fast path on a read-only copy in `a temporary directory` — `objdump -x/-d -M intel`, `strings -a`, `strings -a -e l`, custom PE/RVA/import/UTF-16 xref scripts, and PE resource directory walk. The binary was **never executed**; no software, registry or GUI was touched.
**Evidence tags:** **seen** = literal string, import, resource byte, or disassembly instruction observed in this binary; **inferred** = interpretation of call sequences (static reading, not observed execution); **unknown** = not found (not a proof of absence).

---

## 0. Headline correction: the "no special admin privileges" premise

**seen** — Embedded application manifest, `RT_MANIFEST` type 24 / ID 1 / LANG 1033, file offset `0xb61f50`, size 1789 bytes (VMA `0xb69950`), contains verbatim:

```xml
<assemblyIdentity version="4.0.0.0" processorArchitecture="X86" name="GEEKUNINSTALLER" type="win32" />
...
<trustInfo xmlns="urn:schemas-microsoft-com:asm.v3">
<security>
    <requestedPrivileges>
        <requestedExecutionLevel level="requireAdministrator" uiAccess="false"/>
    </requestedPrivileges>
</security>
</trustInfo>
```

Three copies of `requireAdministrator` exist in `.rsrc` (`0x729891`, `0xb4f035`, `0xb6225d` file offsets); `0xb6225d` is inside the live `RT_MANIFEST` entry above.

**Conclusion:** Geek Uninstaller **does** demand full administrator elevation at launch via UAC. It does **not** run with a standard user token. What it avoids is *extra* privilege takeover: no `SeTakeOwnershipPrivilege`, no ACL rewriting, no `IFileOperation` elevation COM object, no runtime elevation prompt. It runs elevated, enables `SeDebugPrivilege` on that already-elevated token, and falls back to a boot-time pending delete for anything still locked.

---

## 1. Capability map (observed imports)

**seen** — 19 DLLs / 716 imports. Relevant subset with exact IAT VMAs (all calls are `call DWORD PTR ds:<IAT>`):

| API | IAT VMA | Call sites (VA) | Role |
| --- | --- | --- | --- |
| `DeleteFileW` | `0x603548` | `0x408f79`, `0x426b5a`, `0x43c6b0`, `0x442a61`, `0x442a82`, `0x442ad5`, `0x4bc6dc`, `0x4e7072`, `0x59d8ff`, `0x59e23e` | Primary file deletion (wizard: `0x442a61/82/d5`) |
| `RemoveDirectoryW` | `0x603438` | `0x442bf3` | Sole directory deletion in wizard |
| `MoveFileExW` | `0x60344c` | `0x43f78b` | Boot-time pending delete |
| `SHFileOperationW` | `0x603630` | `0x47876e` | Silent permanent shell delete (auxiliary path) |
| `RegDeleteKeyW` | `0x60302c` | `0x442d1d` (+5 others) | Non-recursive registry key deletion |
| `RegDeleteValueW` | `0x603018` | `0x442e84` (+3 others) | Registry value deletion |
| `OpenProcessToken` | `0x60301c` | `0x48bc78`, `0x48bf58` | Token access |
| `LookupPrivilegeValueW` | `0x603024` | `0x48bc90` | Privilege LUID lookup |
| `AdjustTokenPrivileges` | `0x603020` | `0x48bcb2` | Enable `SeDebugPrivilege` |
| `GetTokenInformation` | `0x603044` | `0x48bf73`, `0x48bfa3` | Token groups (SID) |
| `IsValidSid` / `ConvertSidToStringSidW` | `0x603040` / `0x60303c` | `0x48bfaf` / `0x5ad579` | SID validation/stringification |
| `OpenProcess` / `TerminateProcess` | `0x6034d4` / `0x6034d8` | `0x444f5a` / `0x444f6a` (+10) | Kill running processes |
| `CreateToolhelp32Snapshot` / `Process32NextW` / `K32GetModuleFileNameExW` | `0x6033b4` / `0x6033ac` / `0x6033a0` | `0x5ad53d` / `0x5ad549` / `0x5ad555` | Process enumeration |
| `QueryFullProcessImageNameW` | `0x6033b8` | `0x48c6cd` | Process image path |
| `CreateProcessW` | `0x603458` | `0x43d1ad`, `0x4439e1`, `0x48cb1d`, ... | Launch uninstaller / `regsvr32` / `PinToTaskbar.exe` |
| `SetFileAttributesW` | `0x603434` | `0x4435dc`, `0x4bc76c` | Clear file attributes before delete |
| `ShellExecuteExW` / `ShellExecuteW` | `0x603620` / `0x603640` | `0x496275` / 9 sites | Launch / `explorer /select,` |
| `SHGetKnownFolderPath` / `SHGetSpecialFolderPathW` | `0x603624` / `0x603628` | `0x5ad57f` / `0x4799e0` | Protected shell folder resolution |
| `PathMatchSpecW` | `0x603664` | `0x47b063` | Wildcard trace matching |

**seen — explicit negatives** across the full 716-import table and all ASCII/UTF-16 string pools:
- `ntdll.dll`: only `RtlGetVersion`. **No** `NtSetInformationFile`, `NtQueryInformationFile`, `NtQueryDirectoryFile`.
- **No** `IFileOperation`, no `CoCreateInstance` with a shell-file-operation CLSID (ole32 imports are generic COM/OLE).
- **No** `SetNamedSecurityInfoW`, `SetSecurityInfo`, `SetFileSecurityW`, `TakeOwnershipEx`, `SeTakeOwnershipPrivilege`, `SeRestorePrivilege`, `AllocateAndInitializeSid`, `OpenSCManagerW`, `ControlService`, `DeleteService`, `RmStartSession`, `RmRegisterResources`, `RmShutdown`, `IsUserAnAdmin`, `ShellExecuteExW("runas")`, `PendingFileRenameOperations`, or "Protected" as a code string.
- (`ADVAPI32` has only 18 imports: 13 Reg*, `OpenProcessToken`, `AdjustTokenPrivileges`, `LookupPrivilegeValueW`, `ConvertSidToStringSidW`, `IsValidSid`, `GetTokenInformation`.)

---

## 2. Q1 — How an installation folder is tied to a registration

### 2.1 Observed registry sources

**seen** — ARP enumeration (`0x437ca6` region):

| Path string (VA) | Value | Root/view |
| --- | --- | --- |
| `SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\` (`0x60aa00`, xref `0x437ccb`) | `0x80000002` HKLM and `0x80000001` HKCU, `0x20019` (KEY_READ) | both 32/64-bit views via `0x495f60` wrapper |
| `SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData\%s\Products\` (`0x60aa80`, xrefs `0x437d49`, `0x437d91`) | current user SID (`0x6a5a1c`, `0x48bef0`) and `S-1-5-18` (`0x60aa6c`, `0x6a5a24`) | HKLM MSI product codes |
| `SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData` (`0x60d770`, xref `0x446b31`) | `CScannerMSI::ScanMSITraces` | deep MSI traces |
| `HKEY_LOCAL_MACHINE\SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData\%s\Products\%s` (`0x60d7f0`, `0x446c4e`) | MSI found-product log | deep MSI traces |

**seen** — Uninstall-key value names (UTF-16 literals + xrefs): `InstallLocation` (`0x60ba2c`, `0x43df40`), `Inno Setup: App Path` (`0x60ba4c`, `0x43df59`), `InstallDir` (`0x60ba78`, `0x43df72`), `UninstallString` (`0x60a804`, `0x437325`, `0x43d830`), `DisplayIcon` (`0x60b938`, `0x43d7f8`), `SystemComponent` (`0x60bc20`, `0x43dfae`), `ParentKeyName`, `ParentDisplayName`, `ModifyPath`, `DisplayVersion`, `Publisher`, `ReleaseType`, `NoModify`, `WindowsInstaller`, `EstimatedSize`, `URLInfoAbout`, `HelpLink`, `InstallDate`.

### 2.2 Observed precedence — direct registry values first

**seen** — `0x43df38` reads three values in strict order via `0x4235a7` (RegQueryValueExW wrapper), stopping at the first non-empty result:

```asm
43df3c: lea esi,[ecx+0x1c]
43df40: push 0x60ba2c        ; L"InstallLocation"
43df45: push [ebp+0x8]
43df48: call 0x4235a7        ; read value into esi
43df4d: mov eax,[esi]
43df52: cmp DWORD PTR [eax-0xc],0x0   ; empty?
43df56: jne 0x43df82        ; non-empty -> done
43df58: push 0x60ba4c        ; L"Inno Setup: App Path"
...
43df6f: jne 0x43df82
43df71: push 0x60ba78        ; L"InstallDir"
...
43df82: if non-empty, call 0x5670a0 (normalize/trim)
```

### 2.3 Observed fallback chain and false-positive guard

**seen** — `0x437ed8` / `0x437f0e`..`0x4385e5` (logged under `CUninstaller::LoadCachedData`, `0x60abbc`, with source `Uninstaller.cpp` `0x60a878`):

1. **InstallLocation path** → `0x469a80` (safe-path check) → on success logs `Safe path by install location {}` (`0x60ab78`, `0x437f6f`).
2. Empty / rejected → `0x43c21a` + `0x4330c8` parse `UninstallString` into an executable path (`getExeFromUninstallString {} [{}]`, `0x609bd8`) → `0x469a80` → logs `Safe path by uninstall string {}` (`0x60abe0`, `0x438064`).
3. Still empty → `0x43c21a` + `0x432e89` parse `DisplayIcon` (`GetIcon by DisplayIconPath: {}`, `0x609b2c`) → `0x469a80` → logs `Safe path by display icon string {}` (`0x60ac28`, `0x438110`).
4. Heuristic fallback: `0x4344f0` + `0x439c3b` (`FindProgramDirByDisplayName`, `Blackname: {}` `0x60a6e8`, `DisplayName: {}` `0x60a724`) → `0x469a80` → logs `False positive InstallLocation found {}` (`0x60acb0`, `0x438399`) or `Cannot set location for item (false positive risk) {}` (`0x60ad00`, `0x4384f3`); when rejected the location is cleared to `0x605534` (empty string).

**seen** — Root heuristics used by `CInstallLocationFinder` (`0x4330c8` region): `\Program Files\` (`0x60a704`, `0x432eb2`), `c:\windows` (`0x60a688`, `0x43431a`), `uninstall\` (`0x60a64c`, `0x433f06`), `gprogram files` (`0x609c42`), `Found install location in Local AppData Programs: {}` (`0x60a438`, `0x433887`), `GetInstallLocationFromPathLevinshtein ({})` (`0x60a4a8`, `0x433a05` / `0x433af7`), `Beginning while (true) LOOP: LongPathC: {}, first_folder_pos: {}, second_folder_pos: {}, pfiles_pos: {}` (`0x60a568`, `0x433c9b`), `the path is not in program files` (ASCII log in `CInstallLocationFinder::FindByUninstallString`).

**inferred** — There is **no single hardcoded root whitelist** gating ownership. Ownership is a multi-signal confidence decision: explicit registry location value → derived location from uninstall/icon command line → Program Files / Program Files (x86) / Local AppData\Programs / display-name fuzzy match → strict "safe path" validator (`0x469a80`, plus `0x47a640` path normalization and `0x434ed0` shell-folder prefix rejection) → explicit false-positive clearing. `c:\windows` is explicitly excluded. `S-1-5-18` and current-user SID are used to scope MSI product lookups. The companion project doc `docs/REA-FINDINGS.md` (independent Ghidra run) reports CSIDL roots `0x26` Program Files, `0x24` Windows, `0x1a` AppData, `0x23` CommonAppData, `0x16` CommonStartMenu, `0x0b` StartMenu, `0x10` DesktopDirectory, `0x19` CommonDesktopDirectory, `0x25` System, `0x2b` ProgramFilesCommon used by the safe-path guard; this is consistent with `0x469a80` / `0x434ed0` but was not independently disassembled in this lane.

---

## 3. Q2 — Win32 APIs used to delete files, folders and registry keys

### 3.1 File deletion (wizard core: `0x4429d5`, `0x442a55`–`0x442b5e`)

**seen** — `DeleteFileW` called directly, with a bounded 2-second retry loop and `Sleep(100)`:

```asm
442a55: lea esi,[ebx+0x4]                 ; path
442a58: mov DWORD PTR [ebp+0x8],0x7d0     ; 2000 ms budget
442a5f: push DWORD PTR [esi]
442a61: call DWORD PTR ds:0x603548        ; DeleteFileW(path)
442a6b: cmp DWORD PTR [ebp+0x8],0x0
442a6f: jle 0x442a9f
442a80: push DWORD PTR [esi]
442a82: call DWORD PTR ds:0x603548        ; retry DeleteFileW
442a88: sub DWORD PTR [ebp+0x8],0x64      ; -= 100 ms
442a90: call DWORD PTR ds:0x6034b0        ; Sleep(100)
442a9a: lea esi,[ebx+0x4]
442a9d: jmp 0x442a6b
442a9f: call DWORD PTR ds:0x6034e8        ; GetLastError
442aa5: cmp eax,0x5                       ; ERROR_ACCESS_DENIED
442aaa: push esi
442aab: push DWORD PTR ds:0x6a5adc        ; delayed-removal manager
442ab1: call 0x443e6a                     ; queue path for reboot delete
442abf: push 0x60cd08                     ; "> ERROR_ACCESS_DENIED, the file will be deleted on the next system restart"
442b2e: push eax
442b2f: push 0x60cda0                     ; "> DeleteFile failed with error %u"
```

**seen** — Before deletion, `0x4428f1` calls `SendMessageW(..., 0x405, 0, 0)` (UI progress/log callback) and `0x442948` walks the trace object lists calling virtual `[vtable+0x10]` on each trace; `0x4435dc` uses `SetFileAttributesW` to clear attributes on locked files.

### 3.2 Folder deletion (`0x442b61` → `0x442bf3`)

**seen** — `RemoveDirectoryW` is the **only** directory deletion API in the wizard (`0x603438` has exactly one call site, `0x442bf3`):

```asm
442b8d: call DWORD PTR ds:0x60367c        ; PathFileExistsW
442ba7: call 0x442948                     ; delete child file traces first
442bf1: push DWORD PTR [ebx]
442bf3: call DWORD PTR ds:0x603438        ; RemoveDirectoryW(path)
442c12: call DWORD PTR ds:0x6034e8        ; GetLastError
442c36: cmp eax,0x20                      ; ERROR_SHARING_VIOLATION
442c3b: push ebx
442c3c: push DWORD PTR ds:0x6a5adc
442c42: call 0x443e6a                     ; queue path for reboot delete
442c4f: push 0x60ce38                     ; "> ERROR_SHARING_VIOLATION, the folder will be deleted on the next system restart"
442c24: push 0x60cde8                     ; "> RemoveDirectory failed with error %u"
442c6c: push 0x60cee0                     ; "> Unable to remove a non-empty directory. Normally it will be deleted on the next system reboot."
```

**inferred** — Folders are deleted bottom-up: the wizard's trace list contains file traces first, then directory traces, so `RemoveDirectoryW` sees empty directories. If a directory is still non-empty, Geek does **not** recursively delete extra files at that moment; it logs and defers to reboot.

### 3.3 Boot-time pending delete (`0x43f75e`, `0x43f696`, `0x43f7cd`)

**seen** — `0x43f75e` is the single `MoveFileExW` call site:

```asm
43f75e: push ebp
43f765: mov esi,ecx
43f767: call DWORD PTR ds:0x60367c        ; PathFileExistsW(path)
43f76d: test eax,eax
43f76f: jne 0x43f775
43f771: mov al,0x1                        ; absent -> treat as success
43f773: jmp 0x43f796
43f775: push 0x4                          ; MOVEFILE_DELAY_UNTIL_REBOOT
43f786: push 0x0                          ; lpNewFileName = NULL (delete)
43f788: push DWORD PTR [ebp+0x8]          ; path
43f78b: call DWORD PTR ds:0x60344c        ; MoveFileExW
43f791: test eax,eax
43f793: setne al
```

**seen** — `0x43f696` logs `Starting delayed removal (mark items to be removed on the next system boot) ` (`0x60bf00`, xref `0x43f6bc`) and iterates the queued paths (`0x449daa` to collect, `0x43f79b` duplicate check). `0x43f7cd` enumerates directory contents using the wildcard `*.*` (`0x6069e8`) and calls `0x43f75e` for each file, then recurses on subdirectories, logging `> MoveFileEx failed with error %u` (`0x60beb8`, `0x43f877`, `0x43f8f4`) on failure. Cancel gates: `Removal stopped by user` (`0x60c8d4`, `0x440c7f`), `> delayed removal was not scheduled because of the stop` (`0x60c908`, `0x440ca2`), `Removal stopped by user, delayed removal was scheduled only in part` (`0x60c978`, `0x440cdf`).

**inferred** — Geek never writes `PendingFileRenameOperations` itself; it lets `MoveFileExW(path, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)` write that registry value under `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager` (which requires admin — satisfied by `requireAdministrator`). This explains why the string `PendingFileRenameOperations` is absent from the binary.

### 3.4 Auxiliary shell delete (`0x4786xx`)

**seen** — `SHFileOperationW` at `0x47876e`, with `SHFILEOPSTRUCTW` fields `wFunc=0x3` (`FO_DELETE`) and `fFlags=0x0414` (`FOF_NOERRORUI 0x400 | FOF_NOCONFIRMATION 0x10 | FOF_SILENT 0x4`), `pTo=0`, double-NUL `pFrom` built by `0x5b1c70`. This is **silent permanent deletion**, not Recycle Bin (`FOF_ALLOWUNDO 0x40` is not set). **inferred:** auxiliary path (e.g. shortcuts/cache/leftovers), not the main install-folder deleter, which uses `DeleteFileW`/`RemoveDirectoryW`.

### 3.5 Registry deletion

**seen** — `0x442c7a` (registry key) and `0x442d93` (registry value):
- Full path strings such as `HKEY_LOCAL_MACHINE\...` / `HKEY_USERS\` (`0x60cfa4`) are split by `0x56c1c0` on `\` to get the root HKEY constant and subkey; value traces use the `[@]` delimiter (`0x60cfc8`, `0x442dd4`).
- `0x442d1d`: `RegDeleteKeyW(edi /* root */, esi /* subkey */)`. Only `ERROR_FILE_NOT_FOUND (2)` or `ERROR_SUCCESS (0)` are success; otherwise logs `> RegDeleteKey with error %u` (`0x60d074`, `0x442d60`) and `> Unable to remove a non-empty registry key` (`0x60d0b0`, `0x442d7f`). **No recursive `SHDeleteKeyW`**.
- `0x442e6c`: `RegOpenKeyExW(hKey, subkey, 0, 0x2 /* KEY_SET_VALUE */, &h)`, then `0x442e84`: `RegDeleteValueW(h, value)`; on failure logs `> RegDeleteValue failed with error %u` (`0x60cfd0`, `0x442eca`) or `> RegOpenKeyEx failed with error %u` (`0x60d020`, `0x442ed8`).

**seen** — Registry trace roots scanned by `CScannerNormal::ScanRegistry` (`0x4487xx`–`0x448fxx`, logs `[ScanRegistry] start` / `- FindAppDataRegFolder done` / `- RegEnumsKeys HKEY_CURRENT_USER done` / `- RegEnumsKeys HKEY_LOCAL_MACHINE done` / `[ScanRegistry] end`, `0x60dfxx`): recursive HKCU/HKLM `Software` walks plus explicit roots `SOFTWARE\Microsoft\Windows\CurrentVersion\Installer\UserData` (`0x60d770`), `...\Installer\Folders` (`0x60d980`), `SOFTWARE\Microsoft\Windows\CurrentVersion\SideBySide`, `SOFTWARE\Microsoft\Fusion`, `SOFTWARE\Microsoft\Windows\CurrentVersion\Installer`, `Software\Microsoft\Windows\CurrentVersion\App Paths`, `Software\Microsoft\.NETFramework`, `SOFTWARE\Microsoft\Windows\CurrentVersion\Component Based Servicing`, `Software\Classes`, and AppContainer/Metro keys (`Software\Classes\Extensions\ContractId`, `Software\Classes\ActivatableClasses\Package`, `Software\Microsoft\Windows\CurrentVersion\ApplicationView`, `Software\Classes\Local Settings\MrtCache`, `Software\Classes\Local Settings\Software\Microsoft\Windows\CurrentVersion\AppContainer\Mappings\`, `Software\Microsoft\Windows\CurrentVersion\AppSync\DEH\`).

---

## 4. Q3 — Access-denied / protected / admin-owned folder handling

**seen** — Exact decision sequence:
1. **Retry, don't immediately escalate.** `DeleteFileW` retries up to 20 times over 2000 ms with `Sleep(100)` (`0x442a55`–`0x442a9f`).
2. **`ERROR_ACCESS_DENIED (5)` on a file** → append path to a global delayed-removal manager (`0x6a5adc`, `0x443e6a` → `0x449b0d`) and log `> ERROR_ACCESS_DENIED, the file will be deleted on the next system restart` (`0x60cd08`, `0x442abf`, `0x442b07`).
3. **`ERROR_SHARING_VIOLATION (32)` on a folder** → same queue + log `> ERROR_SHARING_VIOLATION, the folder will be deleted on the next system restart` (`0x60ce38`, `0x442c4f`).
4. **Other errors** → log `> DeleteFile failed with error %u` (`0x60cda0`) / `> RemoveDirectory failed with error %u` (`0x60cde8`), increment failure counter (`0x4405db`). Non-empty directory → `> Unable to remove a non-empty directory. Normally it will be deleted on the next system reboot.` (`0x60cee0`).
5. **At the end of the wizard** → `0x43f696` calls `MoveFileExW(path, NULL, 4)` for every queued path (recursively enumerating directories with `*.*`).
6. **Cancel check before every operation** via `0x43f7b1` (checks an abort flag at `[ecx+0xc]`), with cancel logs at `0x440c7f`/`0x440ca2`/`0x440cdf`.

**seen** — No runtime UAC/elevation request: `ShellExecuteExW` is called only once (`0x496275`), with no `runas` verb string; `requireAdministrator` in the manifest is the sole elevation mechanism. No `SeTakeOwnershipPrivilege` string or import; no ACL/SD APIs.

**inferred** — Geek does **not** take ownership of protected/admin-owned folders, does **not** silently skip them (it logs and schedules them), and does **not** ask for elevation mid-removal. Because it is already elevated and has `SeDebugPrivilege`, most admin-owned folders are directly deletable; the residual locked/ACL-denied cases are handled by the reboot queue. Note that `MoveFileExW(..., MOVEFILE_DELAY_UNTIL_REBOOT)` cannot bypass a *denied* ACL on the parent directory at boot time either — the boot deleter runs as SYSTEM but `MoveFileExW` simply adds a rename/delete entry; success still depends on the actual ACL at boot. That is an inherent limit, not a Geek-specific workaround.

---

## 5. Q4 — Running processes, services, and registry cleanup

### 5.1 Running processes

**seen** — `0x48bc50` is the generic privilege enabler:

```asm
48bc71: mov DWORD PTR [ebp-0x18],0x0
48bc78: call DWORD PTR ds:0x60301c        ; OpenProcessToken(hProc, 0x20, &tok)
48bc82: lea eax,[ebp-0x10]
48bc85: mov DWORD PTR [ebp-0x14],0x1      ; PrivilegeCount = 1
48bc90: call DWORD PTR ds:0x603024        ; LookupPrivilegeValueW(NULL, name, &luid)
48bc9a: movzx eax,BYTE PTR [ebp+0x10]     ; bEnable
48bc9e: add eax,eax                       ; SE_PRIVILEGE_ENABLED = 0x2
48bca0: mov DWORD PTR [ebp-0x8],eax       ; tp.Privileges[0].Attributes
48bcb2: call DWORD PTR ds:0x603020        ; AdjustTokenPrivileges(tok, FALSE, &tp, 0x10, NULL, NULL)
48bcc0: call DWORD PTR ds:0x603580        ; CloseHandle(tok)
```

Called with `SeDebugPrivilege` (`0x60b844`) at `0x43d176` (`CUninstallProcess::Uninstall_Thread`, `0x43d2d0`) and `0x48c581` (process enumeration).

**seen** — Process killer at `0x444ee2` (iterates a PID array of 0x2c-byte records, stride `0x2c`):

```asm
444f3f: push DWORD PTR [esi+0x4]                 ; PID
444f42: push 0x60d228                            ; L"TerminateProcess %u"
444f5a: call DWORD PTR ds:0x6034d4               ; OpenProcess(0x1fffff /* PROCESS_ALL_ACCESS */, FALSE, pid)
444f6a: call DWORD PTR ds:0x6034d8               ; TerminateProcess(h, 0)
444f78: call DWORD PTR ds:0x6034e8               ; GetLastError
444f7f: push 0x60d258                            ; "> TerminateProcess failed with error %u"
444f8d: push 0x5dc                               ; 1500 ms
444f95: call DWORD PTR ds:0x603570               ; WaitForSingleObject(h, 1500)
444f9e: call DWORD PTR ds:0x603580               ; CloseHandle(h)
444fb1: push 0x60d2a8                            ; "> OpenProcess failed with error %u"
```

**seen** — `0x444e84` calls `0x48bce0` (which enables `SeDebugPrivilege` via `0x48bc50`) before `0x444817` (child process tree assembly, `CUninstallProcess::WaitForProcessAndChildren` string `0x60b7c4` at `0x43d5a4`). `0x48c540` enables `SeDebugPrivilege` then enumerates with `CreateToolhelp32Snapshot(2)` (`TH32CS_SNAPPROCESS`) at `0x5ad53d`, `Process32FirstW/NextW` (`0x5ad543`/`0x5ad549`), `OpenProcess(0x410 /* PROCESS_QUERY_INFORMATION|PROCESS_VM_READ */)` (`0x48c60d`), `K32GetModuleFileNameExW(h, NULL, buf, 0x800)` (`0x5ad555`) with `QueryFullProcessImageNameW` fallback (`0x48c6cd`), and compares process path against install location (`0x4780d0`). `0x48bf41` reads `GetTokenInformation(TokenGroups)` + `IsValidSid` + `ConvertSidToStringSidW` to classify SIDs (including `S-1-5-18` `0x60aa6c` at `0x437eab` for MSI product enumeration).

**seen** — Uninstaller launch in `CUninstallProcess::Uninstall_Thread` (`0x43d1ad`): `CreateProcessW` with `CREATE_NO_WINDOW (0x8000000)` vs `0x20` depending on a flag, then `WaitForSingleObject` / `GetExitCodeProcess`, and `PostMessageW` (`0x603924`, `0x43d1e0`) to a UI window on error. `CUninstallProcess::Stop failed, please report this problem.` (`0x60b8c0`, `0x43d001`).

### 5.2 Services

**seen** — No service-control imports (`OpenSCManagerW`, `EnumServicesStatusExW`, `ControlService`, `DeleteService`, `StartServiceW`), no `sc.exe` / `net stop` strings. **inferred:** Geek's Force Removal has **no service stop or service deletion step**; services holding files locked are simply left to the reboot pending-delete queue. (Bleep's `bleep_blockers` already does more here.)

### 5.3 Other cleanup side effects

**seen** — COM unregistration: `regsvr32.exe /s /u "%s"` (`0x60cc78`, `0x60cc12`), launched by `CreateProcessW` at `0x4439e1` with `WaitForSingleObject(h, 3000)` (`0xbb8`), logging `> Unregister COM Object: failed to create regsvr32 process` (`0x443a18`).
**seen** — Taskbar unpin: `PinToTaskbar.exe "%s" /unpin "%s"`, log `Unpinning %s from the taskbar` and `> PinToTaskbar failed to start or timed out (%u)`.
**seen** — MSI repair/uninstall rewrite: `msiexec /X` / `msiexec /I` (`CUninstallRegData::ProcessMSIModifyStuff` `0x43dfca`), `msiexec.exe`; `Setting manually MSI /I path for {}` / `Setting manually MSI /X path for {}`.
**seen** — Registry cleanup: recursive trace scan then `RegDeleteKeyW` + `RegDeleteValueW` as in §3.5; no recursive key-delete API.

---

## 6. Q5 — Needle checklist (exact evidence)

| Needle | Result | Evidence |
| --- | --- | --- |
| `Force Removal` | **seen** (localized XML menu labels + confirmation) | `<mnuActionDelete>&amp;Force Removal</mnuActionDelete>`, `<mnuActionDeleteBatch>Batch &amp;Force Removal</mnuActionDeleteBatch>`, `<msgForceRemovalQuestion>Are you sure you want to perform force removal of this program?</msgForceRemovalQuestion>` (English resource `.rsrc\0\XML\242`); UTF-16 key `Messages/msgForceRemovalQuestion` `0x609328` xref `0x42c0aa` |
| `Protected` (as code string) | **not found** | no ASCII/UTF-16 literal; protection is via CSIDL/safe-path logic (`0x469a80`, `0x434ed0`, `0x47a640`) |
| `InstallLocation` | **seen** | `0x60ba2c` xref `0x43df40`; `InstallLocation is empty` `0x609e84` xref `0x430245`; `Safe path by install location {}` `0x60ab78` xref `0x437f6f`; `False positive InstallLocation found {}` `0x60acb0` xref `0x438399`; `Cannot set location for item (false positive risk) {}` `0x60ad00` xref `0x4384f3` |
| `UninstallString` | **seen** | `0x60a804` xrefs `0x437325`, `0x43d830`; `UninstallString: {}` `0x60a8c0` xrefs `0x438e24`, `0x4392be`; `getExeFromUninstallString {} [{}]` `0x609bd8` xref `0x430936`; `Safe path by uninstall string {}` `0x60abe0` xref `0x438064` |
| `DisplayIcon` | **seen** | `0x60b938` xref `0x43d7f8`; `Safe path by display icon string {}` `0x60ac28` xref `0x438110`; RTTI `CFindIconJob::FindIconFromDisplayIcon` |
| `PendingFileRenameOperations` | **not found** (indirect via `MoveFileExW`) | `0x60344c` call `0x43f78b` with flags `0x4`; `Starting delayed removal (mark items to be removed on the next system boot)` `0x60bf00` xref `0x43f6bc` |
| `SeTakeOwnershipPrivilege` | **not found** | full import and string scan; `ADVAPI32` has no ACL/ownership APIs |
| `AdjustTokenPrivileges` | **seen** | `0x603020` call `0x48bcb2`; helper `0x48bc50`; privilege `SeDebugPrivilege` `0x60b844` xrefs `0x43d171`, `0x48c581` |
| `requireAdministrator` | **seen** | `RT_MANIFEST` type 24 / ID 1 at file offset `0xb61f50` (bytes `0xb6225d`), plus copies at `0x729891` and `0xb4f035` |

---

## 7. Concrete recommendations for Bleep's force-removal engine

Bleep's design at the time (per `docs/UNINSTALLERS.md`) is deliberately safer than Geek's: quarantine-first (rename folder to `<path>.bleep-{GUID}`, back up leaf values to `HKCU\Software\Bleep\Recovery\{GUID}`, Undo), refuse MSI/shared/protected roots, opt-in `bleep_blockers` process/service/task handling. Keep that advantage. Adopt only the mechanisms below.

1. **Correct the architectural premise.** Do not try to "match Geek without admin rights": Geek's manifest is `requireAdministrator`. Bleep's standard-token quarantine model is a *different, safer* trade-off. Document it as a deliberate difference, not a parity gap.
2. **Adopt bounded `DeleteFileW` retry before fallback.** Geek's 2 s / 100 ms retry (`0x442a58`–`0x442a9f`) is cheap and resolves transient AV/indexer handles without privilege escalation. Add an equivalent bounded retry to Bleep's purge step before quarantine/pending-delete fallback.
3. **Adopt explicit, opt-in `MoveFileExW(path, NULL, MOVEFILE_DELAY_UNTIL_REBOOT)` as the final fallback** for files/folders that survive retries or quarantine (Geek `0x43f75e`). Do **not** write `PendingFileRenameOperations` directly. Gate it behind an explicit user consent ("delete on next restart"), show the exact queued paths, persist the list in `HKCU\Software\Bleep\Recovery\PendingReboot-{GUID}` for post-restart verification, and reuse Bleep's existing `bleep_pending_reboot()` / boot-GUID reconciliation (`native/pending.c`). This is the single highest-value Geek behaviour to adopt: Bleep currently leaves files on disk after quarantine and does not offer an opt-in reboot delete of locked leftovers.
4. **Fix registry deletion to be actually recursive.** Geek's `RegDeleteKeyW` is non-recursive and bails with `> Unable to remove a non-empty registry key` (`0x442d1d`/`0x60d0b0`). Bleep should use `SHDeleteKeyW` (or explicit bottom-up `RegEnumKeyExW` + `RegDeleteTreeW` on an owned leaf key) **after** re-validating the key is still solely owned by the deregistered app, and log each deleted key/value to the recovery manifest. Never do Geek's broad HKCU/HKLM `Software` recursive sweep (`0x4487xx`); keep Bleep's scoped/owned-leftover model.
5. **Keep the safe-path precedence and false-positive guard.** Geek's order — `InstallLocation` → `Inno Setup: App Path` → `InstallDir` → `UninstallString` → `DisplayIcon` → display-name heuristic, with CSIDL root rejection and false-positive clearing (`0x43df38`, `0x437ed8`, `0x469a80`, `0x60acb0`) — is sound. Bleep already restricts to Program Files / Program Files (x86) / `%LOCALAPPDATA%\Programs` / recorded Inno Setup custom folder; add an explicit `c:\windows` / System / Windows / CommonAppData prefix rejection and an explicit "cannot verify install folder → refuse force removal" outcome with the reason shown to the user.
6. **Do not copy Geek's process/privilege escalation.** `SeDebugPrivilege` + `OpenProcess(PROCESS_ALL_ACCESS)` + `TerminateProcess` with `WaitForSingleObject(1500)` (`0x48bc50`, `0x444f5a`, `0x444f6a`) is invasive and kills unselected child processes. Bleep's `bleep_blockers` (list blockers, `WM_CLOSE`, opt-in force close) is the better model. Use `QueryFullProcessImageNameW` (Geek `0x48c6cd`) instead of `K32GetModuleFileNameExW` for lower required access when enumerating.
7. **Do not copy `SHFileOperationW` silent permanent delete or `regsvr32 /s /u` / taskbar unpin side effects.** Geek's `0x47876e` uses `FO_DELETE | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI` (permanent, no Recycle Bin) and `0x4439e1` runs `regsvr32 /s /u` unprompted. Bleep's recycle/Undo-first policy is strictly safer; if COM unregistration is ever added, make it an opt-in, logged, reversible step.
8. **Consider service handling as a differentiator.** Geek has no service APIs at all. Bleep's `bleep_blockers` service stop/delete is ahead of Geek; keep it and ensure service deletion is recorded in the recovery manifest before execution.
9. **Add Geek-style per-item verbose removal accounting.** Geek's spdlog-style messages (`Removing %s`, `> DeleteFile failed with error %u`, `> ERROR_ACCESS_DENIED, the file will be deleted on the next system restart`, `> RemoveDirectory failed with error %u`, `> RegDeleteKey with error %u`, `> TerminateProcess %u`, `> delayed removal was not scheduled because of the stop`) make failures diagnosable. Bleep reports pass/fail but should expose the exact Win32 error code and the exact disposition (deleted / quarantined / reboot-queued / skipped) per item, plus explicit cancel semantics.

---

## 8. Evidence limits and unknowns

- **Static only.** No execution, API tracing, or registry/file-system observation was performed; call sequences are **inferred** from x86 disassembly, not observed dynamic behaviour.
- **Stripped symbols.** Functions are unnamed; names in this report (`0x4429d5` = file deleter, `0x43f75e` = pending delete, `0x48bc50` = privilege enabler) are inferred from imported APIs, RTTI strings, and log literals. Embedded source paths confirm module boundaries (`UninstallTool\Uninstaller\...`).
- **Duplicate string copies.** Many log strings appear three times (e.g. `0x60cd08`, `0x9a62a0`, `0xdb0d08`) because two large opaque BIN resources embed additional PE/XML payloads; only the `.rdata` copies (`0x60xxxx`) have code xrefs.
- **Unknown / not proven absent:** exact implementation of `0x469a80` / `0x434ed0` (safe-path validator) and `0x43f7cd` (directory enumeration for pending delete) at full source level; whether any dynamically resolved API (`GetProcAddress`) reaches `NtSetInformationFile` or ACL functions (no string evidence for any such name, but `GetProcAddress` `0x603514` exists). The strings `Protected`, `PendingFileRenameOperations`, `SeTakeOwnershipPrivilege`, and service APIs were not found in this binary's imports or string pools — that is an absence of static evidence, not a runtime proof.
