# Bleek 1.0.0 artifact audit

Final measured audit for the Bleek 1.0.0 candidate built with `build.ps1` and compiled with Inno Setup 6.7.4 (`ISCC`, 0 warnings). All three artifacts are `NotSigned`; SmartScreen may warn.

**Platform:** Windows 10/11 x64 only. The installer enforces `MinVersion=10.0` and `ArchitecturesAllowed=x64compatible`; the portable build enforces Windows 10+ x64 at runtime via the native `osguard.c` guard. Static inspection does not establish compatibility on every supported Windows configuration.

## Measured artifacts

| File | Bytes | SHA-256 | PE arch / subsystem | VersionInfo | Authenticode |
| --- | ---: | --- | --- | --- | --- |
| `bleek.exe` (portable GUI) | 3,418,624 | `48CF92F7DCD9CAA602E1E69BA25BCB946EFACEB433053490A27EA2E995F69E5F` | AMD64 / Windows GUI | ProductName=Bleek, FileDescription=Bleek uninstaller, FileVersion=1.0.0.0, ProductVersion=1.0.0.0, InternalName=bleek, OriginalFilename=bleek.exe | `NotSigned` |
| `bleek-cli.exe` (console) | 3,418,624 | `017ECB7AC393F54BB2A65B43777D6685DCBFD1D1119C771CD4C351005250A514` | AMD64 / Windows CUI | ProductName=Bleek, FileDescription=Bleek uninstaller, FileVersion=1.0.0.0, ProductVersion=1.0.0.0, InternalName=bleek, OriginalFilename=bleek.exe | `NotSigned` |
| `bleek-setup-1.0.0.exe` (installer) | 3,409,218 | `DC15579242B383E6AD4F42D2937FB2D94FCB4130F6CDCF69600698EDDB58D9CA` | i386 GUI stub / x64 payload | ProductName=Bleek, ProductVersion=1.0.0, FileVersion=1.0.0.0, CompanyName=nathwn12 | `NotSigned` |

The setup edition is built from `installer/bleek.iss`, which includes `generated/installer.inc.iss`.

Reproduce with:

```powershell
$assets = @('.\bleek.exe', '.\bleek-cli.exe', '.\bleek-setup-1.0.0.exe')
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources .\bleek.exe
```

## Config-driven identity check

All product identity — name, display name, version, publisher, description, AppId, registry key, mutex, GUI/CLI executable names, icon and OS/architecture support — comes solely from `bleek.conf` via `sync-config.ps1`, which generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss`, and syncs `package.blood`. `build.ps1` calls `sync-config.ps1` first. Verified identity values:

- `name=bleek`, `display=Bleek`, `version=1.0.0`, `publisher=nathwn12`, `description=Bleek uninstaller`
- `app_id=23D82AF3-F962-431C-9266-22AC35F17256`, `registry_key=Software\Bleek`, `mutex=BleekSingleInstance`
- `gui_exe=bleek.exe`, `cli_exe=bleek-cli.exe`, `support=Windows 10/11 x64`, `min_os=10.0`, `arch=x64compatible`

Portable file and product versions are stamped from `$($c.version).0` by `rcedit.exe`; the setup edition uses the generated `AppName`, `AppVersion`, `VersionInfoVersion`, `AppId`, `AppMutex`, `MinVersion`, `ArchitecturesAllowed` and `RegKey`. No brand, version, AppId, registry path or install path is hardcoded.

## Gate evidence (final revision)

- `blood check` — ok
- `blood lint` — 0 errors / 0 warnings
- `blood test` — 268 passed / 0 failed / 0 refused
- `pwsh -File .\build.ps1` — ok
- `ISCC` (Inno Setup 6.7.4) — 0 warnings
- Verification harness — `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinel files survived, no lingering Recovery keys)

## Removal and recovery

The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, **all detected matches start selected; possible-tier matches are visually marked.** Review paths and clear anything you want to keep before choosing **Delete selected (N)**. **Checked leftovers are never deleted automatically**; no leftover is removed without that explicit confirmation. Cleanup proceeds without individual prompts once confirmed.

The installer's uninstaller additionally offers an **optional in-depth leftover scan** of its own installation (remaining files, shortcuts pointing into the install directory, product registry values/subkeys and HKCU Run entries). Verified items start checked, uncertain items (subdirectories and subkeys that may hold user data or state) start unchecked, and `Software\Bleek\Recovery` records are always preserved. Checked items are deleted only after explicit **Delete selected (N)** confirmation; **Force remove all** offers forced batch removal with locked files scheduled for deletion on restart after its own confirmation.

**Force Removal** (`Shift+Del` with GUI multi-selection; `--force-batch --yes` on the CLI; **Force remove all** in the installer's uninstaller) skips the publisher uninstaller: the restore-point preference is opt-in and off by default; with it on, Bleek takes a Windows restore point first (and stops if that fails), then sends the installation folder directly to the Recycle Bin and deletes the entry. The folder stays recoverable from the Recycle Bin until it is emptied. Permanent deletion bypasses the Recycle Bin. Restoring files alone cannot restore removed services, scheduled tasks or registry entries.

## Evidence limits and pending checks

- **Manual installer VM test still pending:** interactive install and uninstall-time pass on a disposable Windows VM (optional scan, skippable, **Delete selected (N)** confirmation, **Force remove all** with restart scheduling, `Software\Bleek\Recovery` protection) has not been run.
- **Interactive GUI review pass still pending:** menus, panels, DPI scaling, preselect/deselect and the **Delete selected (N)** confirmation flow have not been exercised interactively.
- Pre-law build: open DESIGN-LAW violations remain — Law 5 (`OwnedCleanRun` cleans synchronously on the UI thread) and Law 9 residue (quarantine GUID recovery records persist between operations by design until purge; a process killed mid-operation can leave at most one pid-named temp per surface until the next launch sweep). Per-chunk manifest GUID tags and the ephemeral batch tag are deleted at operation end. There is no persistent cache; the only standing creation is the `view.ini` preference (see [Capabilities](CAPABILITIES.md)). Golden-state claims require zero open violations.
- Coverage of `UFH\SHC` is unconfirmed. The review tree does not list individual registry values or show per-file sizes and dates.