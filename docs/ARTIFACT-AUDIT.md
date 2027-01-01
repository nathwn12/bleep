# Bleek 1.0.0 artifact audit

Final measured audit for the Bleek 1.0.0 candidate built with `build.ps1` and compiled with Inno Setup 6.7.4 (`ISCC`, 0 warnings). All three artifacts are `NotSigned`; SmartScreen may warn.

**Platform:** Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime). `bleek.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable build's native `osguard.c` guard requires an AMD64 process on build >= 14393 (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only. Static inspection does not establish compatibility on every supported Windows configuration.

## Measured artifacts

| File | Bytes | SHA-256 | PE arch / subsystem | VersionInfo | Authenticode |
| --- | ---: | --- | --- | --- | --- |
| `Desktop\bleek\bleek.exe` (portable GUI) | 3,512,832 | `38EF5177EA99659292C8811BD739399F71FA5182FF85B1D90AB086BA9B25F62A` | AMD64 / Windows GUI | ProductName=Bleek, FileDescription=Bleek uninstaller, FileVersion=1.0.0.0, ProductVersion=1.0.0.0, InternalName=bleek, OriginalFilename=bleek.exe | `NotSigned` |
| `Desktop\bleek\bleek-cli.exe` (console) | 3,512,832 | `5920EBB1F686D789874794A82E64D775A085B43C0F66FC16B4AE54B482EC2634` | AMD64 / Windows CUI | ProductName=Bleek, FileDescription=Bleek uninstaller, FileVersion=1.0.0.0, ProductVersion=1.0.0.0, InternalName=bleek, OriginalFilename=bleek-cli.exe | `NotSigned` |
| `Desktop\bleek\bleek-setup-1.0.0.exe` (installer) | 3,476,676 | `2A33A924208A751C04913447A029FF1E3057CC96CBC00E66A2BD92F7B087A2EE` | i386 GUI stub / x64 payload | ProductName=Bleek, FileDescription=Bleek Setup, FileVersion=1.0.0.0, ProductVersion=1.0.0, CompanyName=nathwn12 | `NotSigned` |

The GUI and CLI PE resources now carry their own distinct `OriginalFilename` (`bleek.exe` vs `bleek-cli.exe`), while sharing ProductName, FileDescription, FileVersion, ProductVersion and InternalName. The x64 payloads embedded by ISCC in `bleek-setup-1.0.0.exe` match the corresponding repo-root and `Desktop\bleek\` hashes of `bleek.exe` and `bleek-cli.exe` above.

**Documentation capture fixture (`docs/screenshot.png`):** 113,539 B, SHA-256 `34CE85D507DB9BBC1874CA8A45513EF3D7526CE1821C18A80A8A971EB1327EC5`. The `--screenshot-dir <dir>` fixture uses 18 real public brand-style 48×48 ICOs embedded in `fixture_icons.c` (`#embed` from `assets/fixture-icons/`); the native helper materializes them **only** inside the explicit capture directory's `<dir>\fixture-icons\` subfolder and deletes its 18 named files and the empty subfolder immediately after capture. The fixture inventory contains no owner data or host paths, skips ARP/Store enumeration and all removal/scan/trace flows, and renders in a hidden window. `docs/about.png` remains 13,442 B, SHA-256 `526E26FB8D8688703B39D37F7C8B71C7980A616D410A1E7B185A793439B29EEF`. No host files outside the explicit capture dir are created or mutated.

Local test builds deliver all three artifacts together in `Desktop\bleek\` (the config's `name` folder): `build.ps1` copies both executables there with forced overwrite, and `ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss` writes the setup edition into the same folder. The setup edition is built from `installer/bleek.iss`, which includes `generated/installer.inc.iss`.

Reproduce with:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleek\bleek.exe", "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe", "$env:USERPROFILE\Desktop\bleek\bleek-setup-1.0.0.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleek\bleek.exe"
```

## Config-driven identity check

All product identity — name, display name, version, publisher, description, AppId, registry key, mutex, GUI/CLI executable names, icon and OS/architecture support — comes solely from `bleek.conf` via `sync-config.ps1`, which generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss`, and syncs `package.blood`. `build.ps1` calls `sync-config.ps1` first. Verified identity values:

- `name=bleek`, `display=Bleek`, `version=1.0.0`, `publisher=nathwn12`, `description=Bleek uninstaller`
- `app_id=23D82AF3-F962-431C-9266-22AC35F17256`, `registry_key=Software\Bleek`, `mutex=BleekSingleInstance`
- `gui_exe=bleek.exe`, `cli_exe=bleek-cli.exe`, `support=Windows 10/11 x64` (display label), `min_os=10.0.14393`, `arch=x64compatible` — enforced floor: Windows 10 1607 (build 14393)+ or Windows 11 x64 on AMD64

Portable file and product versions are stamped from `$($c.version).0` by `rcedit.exe`; the setup edition uses the generated `AppName`, `AppVersion`, `VersionInfoVersion`, `AppId`, `AppMutex`, `MinVersion`, `ArchitecturesAllowed` and `RegKey`. No brand, version, AppId, registry path or install path is hardcoded.

## Gate evidence (final revision)

- `blood check` — ok
- `blood lint` — 0 errors / 0 warnings
- `blood test` — 279 passed / 0 failed / 0 refused
- `pwsh -File .\build.ps1` — ok
- `ISCC` (Inno Setup 6.7.4) — 0 warnings
- Verification harness — `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinel files survived, no lingering Recovery keys)

## Removal and recovery

The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, **all detected matches start selected; possible-tier matches are visually marked.** Review paths and clear anything you want to keep before choosing **Delete selected (N)**. **Checked leftovers are never deleted automatically**; no leftover is removed without that explicit confirmation. Cleanup proceeds without individual prompts once confirmed.

The installer's uninstaller additionally offers an **optional in-depth leftover scan** of its own installation. Only the two installed executables (`bleek.exe` and `bleek-cli.exe`) in `{app}` start checked; every other file and directory under `{app}` (possible user data) and registry subkeys that may hold state start unchecked, and **unchecked items are never deleted**, including in forced mode. Original file attributes are restored if deletion is skipped or fails. Verified matches (shortcuts pointing into `{app}`, direct product registry values and `Run` values pointing to `{app}\bleek.exe`) start checked. The scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values in each hive; `Software\Bleek\Recovery` is protected in every hive. Only currently loaded user hives and profile Desktop/Start Menu Programs folders are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately. Checked items are deleted only after explicit **Delete selected (N)** confirmation; **Force selected (N) (restart)** offers forced batch removal of checked items with locked files scheduled for deletion on restart via `RestartReplace` after its own confirmation.

**Force Removal** (`Shift+Del` with GUI multi-selection; `--force-batch --yes` on the CLI; **Force selected (N) (restart)** for checked items only in the installer's uninstaller) skips the publisher uninstaller: the restore-point preference is opt-in and off by default; with it on, Bleek takes a Windows restore point first (and stops if that fails), then sends the installation folder directly to the Recycle Bin and deletes the entry. The folder stays recoverable from the Recycle Bin until it is emptied. Permanent deletion bypasses the Recycle Bin. Restoring files alone cannot restore removed services, scheduled tasks or registry entries.

## Evidence limits and pending checks

- **Manual installer VM test still pending:** interactive install and uninstall-time pass on a disposable Windows VM (optional scan, skippable, conservative `{app}` preselection, `HKLM` + loaded `HKEY_USERS` SID and per-user profile shortcut/Run scan, **Delete selected (N)** confirmation, **Force selected (N) (restart)** with checked-only restart scheduling, `Software\Bleek\Recovery` protection in every hive) has not been run.
- **Interactive GUI review pass still pending:** menus, panels, DPI scaling, preselect/deselect and the **Delete selected (N)** confirmation flow have not been exercised interactively.
- Pre-law build: open DESIGN-LAW violations remain — Law 5 (`OwnedCleanRun` cleans synchronously on the UI thread) and Law 9 residue (quarantine GUID recovery records persist between operations by design until purge; a process killed mid-operation can leave at most one pid-named temp per surface until the next launch sweep). Per-chunk manifest GUID tags and the ephemeral batch tag are deleted at operation end. There is no persistent cache; the only standing creation is the `view.ini` preference (see [Capabilities](CAPABILITIES.md)). Golden-state claims require zero open violations.
- Coverage of `UFH\SHC` is unconfirmed. The review tree does not list individual registry values or show per-file sizes and dates.