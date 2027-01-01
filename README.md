<p align="center"><img src="assets/bleek-512.png" width="112" alt=""></p>

# Bleek

A clean-room uninstaller for **Windows 10 1607 (build 14393)+ or Windows 11 x64**, written in Blood. Browse desktop and Store apps, run an uninstaller, then review the files, shortcuts and registry entries it left behind.

**[Release notes](RELEASE.md)** · **[Artifact audit](docs/ARTIFACT-AUDIT.md)** · **[Release checklist](docs/RELEASE-CHECKLIST.md)**

English · Unsigned · Windows 10 1607 (build 14393)+ or Windows 11 x64

<p align="center"><img src="docs/screenshot.png" width="640" alt="Bleek main window"></p>
<p align="center"><img src="docs/about.png" width="380" alt="About Bleek"></p>

## Two editions

| Edition | Artifact | How to use it |
| --- | --- | --- |
| Portable | `Desktop\bleek\bleek.exe` (GUI) and `Desktop\bleek\bleek-cli.exe` (console) | Run directly; no installation, no scheduled task, no startup entry. |
| Installer | `Desktop\bleek\bleek-setup-1.0.0.exe` | Built from `installer/bleek.iss`, which includes `generated/installer.inc.iss`; installs both executables and offers an optional desktop shortcut. Its uninstaller offers an **optional in-depth leftover scan** with explicit confirmation, checked-only forced batch removal (**Force selected (N) (restart)**, scheduling locked checked files for deletion on restart), and protection of `Software\Bleek\Recovery` records in every hive; **unchecked items are never deleted**. |

**Installer uninstall scan:** only `bleek.exe` and `bleek-cli.exe` in `{app}` start checked; other files and directories (possible user data) start unchecked, and **unchecked items are never deleted**. The scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleek.exe`; `Software\Bleek\Recovery` is protected in every hive. Only currently loaded user hives and profile roots are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately. See [Uninstallers](docs/UNINSTALLERS.md).

Both editions are unsigned; SmartScreen may warn. **Windows 10 1607 (build 14393)+ or Windows 11 x64:** `bleek.conf` sets `min_os = "10.0.14393"`, the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition's native `osguard.c` guard requires an AMD64 process on build 14393 or newer (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits setup on ARM64 Windows with x64 emulation, but the supported runtime is x64 only. The installer is English-only and requires administrator privileges.

## Remove an app

1. Run `bleek.exe`. Type part of an app name in the footer search box (or just start typing) to find it.
2. Right-click the app and choose **Uninstall**, or use **Action → Uninstall**. **Enter** or **F10** opens the same menu for the selected app.
3. The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, after the vendor uninstaller exits, Bleek scans for leftovers. **All detected matches start selected; possible-tier matches are visually marked.** Clear anything you want to keep.
4. Review the list and choose **Delete selected (N)** beside **Close** — **checked leftovers are never deleted automatically**; that confirmation is required (click again to confirm). The button shows progress while deleting; closing the summary requires no further cleanup action.

> [!WARNING]
> **Force Removal** (`Shift+Del`) skips the publisher uninstaller. Click **Force remove now** to confirm — that click yanks the verified installation folder, deletes the entry, then scans for leftovers. Back up app data first. Use this option only when you understand what the app owns. **Ctrl+click** toggles programs in the selection and **Shift+click** selects a range; **Force Removal** then acts on every selected program (the batch buttons show the count), while standard Uninstall always acts on the single selected program. Forced batch removal is also available from the CLI with `--force-batch` (`--yes` is required to execute), and from the installer's own uninstaller with **Force selected (N) (restart)** (checked items only; locked checked files scheduled for deletion on restart; **unchecked items are never deleted**, `Software\Bleek\Recovery` records preserved in every hive).

## What counts as a leftover

A leftover is anything belonging to the removed app that the uninstaller left behind. Bleek scans for:

- **Files and folders** — install-directory remnants and app-data traces
- **Shortcuts** — Desktop, Start Menu and Startup links
- **Registry entries** — uninstall registration, App Paths, Classes and Installer data
- **Services and scheduled tasks** belonging to the app

| Ending | What you see |
| --- | --- |
| Vendor finished, nothing detected | Dialog closes itself; status reads "removed — nothing detected left behind" |
| Vendor finished, leftovers found | When the optional leftover scan is enabled, leftovers are presented for review; check the items to delete and confirm with **Delete selected (N)** (nothing is deleted automatically) |
| Vendor cancelled or failed | "Still installed" — Bleek removes nothing and does not scan |
| Restart required | Bleek says so and records the restart check; scan after rebooting |
| Force removal | Folder recycled directly, entry deleted, leftovers scanned; fully swept auto-closes as above |

## What can be recovered?

| Item | What Bleek does |
| --- | --- |
| Files, folders and shortcuts | Requests removal through the Recycle Bin. Check the bin before relying on recovery. |
| Registry entries | Backs up eligible entries before deletion. Restoring files does not restore the registry. |
| Services and scheduled tasks | Stops and removes services and deletes tasks. These changes have no Recycle Bin undo. |

Force-removed folders go straight to the Recycle Bin (recoverable until emptied); the restore-point preference is opt-in and off by default — with it on, a Windows restore point is taken first and force removal stops if that fails. Native cleanup runs synchronously and may briefly block interaction. The removal flow was tested end-to-end with a disposable per-user test app over the CLI (standard and force removal); see [Measurements](docs/10WH.md). **Live GUI interaction (menus, panels, DPI scaling, interactive review/delete pass) remains to be exercised interactively.**

## Command line

Removal also runs without the window (exact app names):

```powershell
.\bleek-cli.exe --mode ultra-fast --json
.\bleek-cli.exe --batch "App Name" --yes
.\bleek-cli.exe --batch "App Name" --force-batch --yes
.\bleek-cli.exe --batch "App Name" --silent --yes
.\bleek-cli.exe --portable "D:\Tools\App" --dry-run
.\bleek-cli.exe --winget-uninstall Publisher.App --dry-run
.\bleek-cli.exe --undo "{GUID}" --dry-run
```

`--portable` recycles an explicit folder with no registration (protected roots and shared folders are refused; services/tasks cannot be undone). `--silent` prefers each app's registered `QuietUninstallString`; the batch preview label says which apps fall back to interactive. `--force-batch` performs forced batch removal of an exact-name batch and requires `--yes` to execute (without `--yes` it only previews). `--winget-uninstall` runs the System32 `winget.exe` with an exact id. `--undo TAG` restores a quarantined folder from its recovery record in a later session. Mutating portable/winget/undo runs append a JSONL audit line under the local application data log directory derived from the configured product name. After a standard batch, Bleek re-scans each target and prints error-tier/possible-tier leftover counts; possible-tier items are never auto-deleted. Set `<NAME>_WORKERS=1..32` (with `<NAME>` uppercased from `bleek.conf`) to override the automatic scan-worker count.

## Identity and configuration (single source of truth)

`bleek.conf` is the single source of truth for the product name, display name, version, publisher, description, AppId, registry key, mutex, GUI/CLI executable names and supported OS/architecture. `sync-config.ps1` generates:

- `generated/identity.blood` (namespace `bleek`, constants `NAME`, `DISPLAY`, `VERSION`, `PUBLISHER`, `DESCRIPTION`, `APP_ID`, `REG_KEY`, `REG_ROOT`, `MUTEX`, `GUI_EXE`, `CLI_EXE`, `SUPPORT`) — automatically part of the Bleek package;
- `generated/identity.h` for the native C layer;
- `generated/installer.inc.iss` included by `installer/bleek.iss`, plus a root `identity.h` copy so native C sources can `#include "identity.h"`.

`build.ps1` calls `sync-config.ps1` first, so no version, brand string, registry path or executable name is hardcoded in Blood source, build scripts or installer scripts. To change identity or bump the version, edit `bleek.conf` and regenerate — do not hand-edit generated files.

## Build and test

Prerequisites on Windows 10 1607 (build 14393)+ or Windows 11 x64, all on `PATH`:

- PowerShell 7 (`pwsh`) — `build.ps1` requires it.
- [Blood](https://github.com/anomalyco/blood) 0.0.25 (`blood --version` reports it; dependencies are pinned in `package.lock` to `refs/tags/v0.0.25`).
- Clang and LLVM tools used by the build: `llvm-objcopy` and `llvm-strip` (the repo pins no Clang/LLVM version).
- `rcedit.exe` (stamps the PE version and icon).
- Inno Setup 6 (`ISCC`) to compile `installer/bleek.iss` into the setup edition.

From a clean copy of the repo:

```powershell
git clone https://github.com/nathwn12/bleek.git
Set-Location .\bleek
blood check
blood lint
blood test
pwsh -File .\build.ps1
ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss
```

Expected results: `blood test` reports all tests passing; `build.ps1` syncs identity from `bleek.conf`, writes the portable GUI executable `bleek.exe` and the console build `bleek-cli.exe` in the repo root (stamped with the version from `bleek.conf`), then copies both with forced overwrite into `Desktop\bleek\` (the config's `name` folder on the Desktop); `ISCC` produces the setup edition named from the config's display name and version in `Desktop\bleek\`. All three local test artifacts live together in `Desktop\bleek\` and are refreshed on every build. No source edits are hidden in the build beyond `sync-config.ps1` regenerating its outputs (including the `version` field in `package.blood`).

Smoke-check the console build:

```powershell
& "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe" --help
& "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe" --mode ultra-fast --json
```

## Documentation

| Start here | Guides |
| --- | --- |
| Using Bleek | [Design law](docs/DESIGN-LAW.md) · [Capabilities](docs/CAPABILITIES.md) · [Uninstallers](docs/UNINSTALLERS.md) · [Store apps](docs/APPX-NOTES.md) |
| Release evidence | [Changelog](CHANGELOG.md) · [Measurements](docs/10WH.md) · [Artifact audit](docs/ARTIFACT-AUDIT.md) · [Checklist](docs/RELEASE-CHECKLIST.md) |
| Development | [Contributing](CONTRIBUTING.md) · [Rule schema](docs/RULE-SCHEMA.md) · [Performance](docs/PERFORMANCE.md) · [Roadmap](docs/ROADMAP.md) |

[MIT license](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Embedded Cinzel-Bold font license](assets/fonts/Cinzel-OFL.txt) · [Inter font license (shipped, not embedded)](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono font license (shipped, not embedded)](assets/fonts/IBMPlexMono-OFL.txt) (only Cinzel-Bold is embedded in the app; Inter and IBM Plex Mono licenses ship in `assets/fonts/` but those faces are not embedded)
