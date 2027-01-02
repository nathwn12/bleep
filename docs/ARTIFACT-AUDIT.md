# Bleep 0.1.1 artifact audit

Local measured audit for the Bleep 0.1.1 release candidate built with `scripts/build.ps1` and compiled with Inno Setup 6.7.4 (`ISCC`, 0 warnings). All three artifacts are `NotSigned`; SmartScreen may warn. This candidate is local only and has not been published.

**Platform:** Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime). `bleep.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable build's native `native/osguard.c` guard requires an AMD64 process on build >= 14393 (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only. Static inspection does not establish compatibility on every supported Windows configuration.

## Measured artifacts

| File | Bytes | SHA-256 | PE arch / subsystem | VersionInfo | Authenticode |
| --- | ---: | --- | --- | --- | --- |
| `Desktop\bleep\bleep.exe` (portable GUI) | 3,517,952 | `9CC7B301682E4B3E2A7FA5409B00341A4FD9882F681551129A2637E543AFDAAE` | AMD64 / Windows GUI | ProductName=Bleep, FileDescription=Bleep uninstaller, FileVersion=0.1.1.0, ProductVersion=0.1.1.0, InternalName=bleep, OriginalFilename=bleep.exe | `NotSigned` |
| `Desktop\bleep\bleep-cli.exe` (console) | 3,517,952 | `5D7EF90FDD9F09A2194721C8A7D549EA7B8823077B8A024A280EEF013CC6056E` | AMD64 / Windows CUI | ProductName=Bleep, FileDescription=Bleep uninstaller, FileVersion=0.1.1.0, ProductVersion=0.1.1.0, InternalName=bleep, OriginalFilename=bleep-cli.exe | `NotSigned` |
| `Desktop\bleep\bleep-setup.exe` (installer) | 3,478,876 | `4D0D69C94F53548752FE26A6335EA07AD0A2CE601A0980B1989CA7FCC898C163` | i386 GUI stub / x64 payload | ProductName=Bleep, FileDescription=Bleep Setup, FileVersion=0.1.1.0, ProductVersion=0.1.1, CompanyName=nathwn12 | `NotSigned` |

The GUI and CLI PE resources carry their own distinct `OriginalFilename` (`bleep.exe` vs `bleep-cli.exe`), while sharing ProductName, FileDescription, FileVersion, ProductVersion and InternalName. The x64 payloads embedded by ISCC in `bleep-setup.exe` are read from `build\bleep.exe` and `build\bleep-cli.exe`, which match the `Desktop\bleep\` copies and hashes above.

**Documentation capture fixture (`docs/screenshot.png`):** 113,410 B, SHA-256 `16477115A3D1374A43CA564B19EECD764B47EB52DC70FD071A006DC2601CCA77` (unchanged from v0.1.0). The `--screenshot-dir <dir>` fixture uses 18 real public brand-style 48×48 ICOs embedded in `native/fixture_icons.c` (`#embed` from `assets/fixture-icons/`); the native helper materializes them **only** inside the explicit capture directory's `<dir>\fixture-icons\` subfolder and deletes its 18 named files and the empty subfolder immediately after capture. The fixture inventory contains no owner data or host paths, skips ARP/Store enumeration and all removal/scan/trace flows, and renders in a hidden window. No host files outside the explicit capture dir are created or mutated.

Local test builds deliver all three artifacts together in `Desktop\bleep\` (the config's `name` folder): `scripts/build.ps1` writes the portable executables to ignored `build\` and copies them to `Desktop\bleep\` with forced overwrite, and `ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` writes the setup edition into the same folder. The setup edition is built from `installer/bleep.iss`, which includes `generated/installer.inc.iss`.

Reproduce with:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleep\bleep.exe", "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe", "$env:USERPROFILE\Desktop\bleep\bleep-setup.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleep\bleep.exe"
```

## Config-driven identity check

All product identity — name, display name, version, publisher, description, AppId, registry key, mutex, GUI/CLI executable names, icon and OS/architecture support — comes solely from `bleep.conf` via `scripts/sync-config.ps1`, which generates `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h` and `generated/installer.inc.iss`, and syncs `package.blood`. `scripts/build.ps1` calls sync first. Native sources include `../generated/identity.h` / `../generated/icon_embed.h`; no root header copies exist. Internal recovery value names and cleanup tags retain a stable `Bleep` prefix for compatibility. Verified identity values:

- `name=bleep`, `display=Bleep`, `version=0.1.1`, `publisher=nathwn12`, `description=Bleep uninstaller`
- `app_id=23D82AF3-F962-431C-9266-22AC35F17256`, `registry_key=Software\Bleep`, `mutex=BleepSingleInstance`
- `gui_exe=bleep.exe`, `cli_exe=bleep-cli.exe`, `support=Windows 10/11 x64` (display label), `min_os=10.0.14393`, `arch=x64compatible` — enforced floor: Windows 10 1607 (build 14393)+ or Windows 11 x64 on AMD64

Portable file and product versions are stamped from `$($c.version).0` by `rcedit.exe`; the setup edition uses the generated `AppName`, `AppVersion`, `VersionInfoVersion`, `AppId`, `AppMutex`, `MinVersion`, `ArchitecturesAllowed` and `RegKey`. No brand, version, AppId, registry path or install path is hardcoded in the build identity path.

## Gate evidence (0.1.1 candidate)

- `blood check` — ok
- `blood lint` — 0 errors (advice only)
- `blood test` — 282 passed / 0 failed / 0 refused
- `pwsh -File .\scripts\build.ps1` — ok (`build\bleep.exe`, `build\bleep-cli.exe`; copied to `Desktop\bleep\`)
- `ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` (Inno Setup 6.7.4) — successful compile
- `node readme-kit/readme-kit.mjs lint .` — PASS
- `pwsh -File .\scripts\sync-config.ps1` — deterministic (no diff after sync)

## Removal and recovery

The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, **all detected matches start selected; possible-tier matches are visually marked.** Review paths and clear anything you want to keep before choosing **Delete selected (N)**. **Checked leftovers are never deleted automatically**; no leftover is removed without that explicit confirmation. Cleanup proceeds without individual prompts once confirmed.

The installer's uninstaller additionally offers an **optional in-depth leftover scan** of its own installation. Only the two installed executables (`bleep.exe` and `bleep-cli.exe`) in `{app}` start checked; every other file and directory under `{app}` (possible user data) and registry subkeys that may hold state start unchecked, and **unchecked items are never deleted**, including in forced mode. Original file attributes are restored if deletion is skipped or fails. Verified matches (shortcuts pointing into `{app}`, direct product registry values and `Run` values pointing to `{app}\bleep.exe`) start checked. The scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values in each hive; `Software\Bleep\Recovery` is protected in every hive (case-insensitively). Checked files, shortcuts and registry entries are processed before checked directories, and directories are removed deepest-first only when empty. Only currently loaded user hives and profile Desktop/Start Menu Programs folders are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately. Checked items are deleted only after explicit **Delete selected (N)** confirmation; **Force selected (N) (restart)** offers forced batch removal of checked items with locked files scheduled for deletion on restart via `RestartReplace` after its own confirmation.

**Force Removal** (`Shift+Del` with GUI multi-selection; `--force-batch --yes` on the CLI; **Force selected (N) (restart)** for checked items only in the installer's uninstaller) skips the publisher uninstaller: the restore-point preference is opt-in and off by default; with it on, Bleep takes a Windows restore point first (and stops if that fails), then sends the installation folder directly to the Recycle Bin and deletes the entry. The folder stays recoverable from the Recycle Bin until it is emptied. Permanent deletion bypasses the Recycle Bin. Restoring files alone cannot restore removed services, scheduled tasks or registry entries.

## Evidence limits and pending checks

- **Manual installer VM test still pending:** interactive install and uninstall-time pass on a disposable Windows VM (optional scan, skippable, conservative `{app}` preselection, `HKLM` + loaded `HKEY_USERS` SID and per-user profile shortcut/Run scan, **Delete selected (N)** confirmation, **Force selected (N) (restart)** with checked-only restart scheduling, `Software\Bleep\Recovery` protection in every hive) has not been run.
- **Interactive GUI review pass still pending:** menus, panels, DPI scaling, preselect/deselect and the **Delete selected (N)** confirmation flow have not been exercised interactively.
- Pre-law build: open DESIGN-LAW violations remain - Law 5 (`OwnedCleanRun` cleans synchronously on the UI thread) and Law 9 residue (quarantine GUID recovery records persist between operations by design until purge; a process killed mid-operation can leave at most one pid-named temp per surface until the next launch sweep). Per-chunk manifest GUID tags and the ephemeral batch tag are deleted at operation end. There is no persistent cache; the only standing creation is the `view.ini` preference (see [Capabilities](CAPABILITIES.md)). Golden-state claims require zero open violations.
- Coverage of `UFH\SHC` is unconfirmed. The review tree does not list individual registry values or show per-file sizes and dates.
