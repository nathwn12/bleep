<!-- readme-kit:begin hero -->
<div align="center">

<img src="assets/bleep-banner.png" alt="Bleep - clean-room Windows uninstaller" width="960">

<h1>Bleep</h1>

**Uninstall desktop and Store apps, then review every leftover before anything is deleted.**

![Version](https://img.shields.io/badge/version-v0.1.0-F9726E) ![Platform](https://img.shields.io/badge/Windows-10%201607%2B%20%2F%2011%20x64-170F12) ![License](https://img.shields.io/badge/license-MIT-FFF0EA) ![Signature](https://img.shields.io/badge/signature-unsigned-F9726E)

[Quick Start](#quick-start) • [Use it](#use-it) • [Automate it](#automate-it) • [Build it](#build-it) • [Safety](#safety-and-recovery) • [Docs](#documentation)

</div>
<!-- readme-kit:end hero -->

<p align="center"><img src="docs/screenshot.png" width="604" alt="Bleep main window"></p>
<p align="center"><em>Deterministic documentation capture: 18 everyday-Windows fixture rows rendered with real public brand-style app icons (no owner apps, paths, or usernames), captured headlessly via <code>bleep.exe --screenshot-dir &lt;dir&gt;</code> in a hidden window without focus steal. This documentation capture does NOT count as owner-driven GUI verification (<a href="docs/DESIGN-LAW.md">DESIGN-LAW</a> Law 4).</em></p>

## Quick Start

Pick your path:

| Path | Goal | Jump to |
| --- | --- | --- |
| **Use it** | Remove an app in the GUI and review leftovers | [Use it](#use-it) |
| **Automate it** | Scan, batch, force-remove or undo from the console | [Automate it](#automate-it) |
| **Build it** | Compile from source and check the artifacts | [Build it](#build-it) |

Local test builds put all three 0.1.0 artifacts together in `Desktop\bleep\`:

```powershell
& "$env:USERPROFILE\Desktop\bleep\bleep.exe"
& "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe" --help
```

**Platform:** Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime). English-only, **unsigned (`NotSigned`)** — SmartScreen may warn.

## Use it

| Edition | Files in `Desktop\bleep\` | How to run | Notes |
| --- | --- | --- | --- |
| **Portable** | `bleep.exe` (GUI), `bleep-cli.exe` (console) | Run directly | No installation, scheduled task or startup entry. |
| **Installer** | `bleep-setup.exe` | Run setup (admin) | Installs both executables, offers an optional desktop shortcut; its uninstaller has its own leftover scan. |

**Remove an app:**

1. Launch `bleep.exe`. Type part of a name in the footer search box (or just start typing) to filter desktop and Store apps.
2. Right-click an app → **Uninstall**, or press **Enter** / **F10** to open the Action menu. **Ctrl+click** toggles entries; **Shift+click** selects a range.
3. After the publisher uninstaller exits, the optional **in-depth leftover scan** runs. Toggle it with **View → Auto scan: on/off** (default on, persisted). All matches start selected; possible-tier matches are visually marked.
4. Uncheck anything you want to keep, then click **Delete selected (N)** beside **Close** and click again to confirm. **Checked leftovers are never deleted automatically.**

| Outcome | What you see |
| --- | --- |
| Vendor finished, nothing detected | Dialog closes; status reads "removed — nothing detected left behind" |
| Vendor finished, leftovers found | Review list; uncheck what to keep, then confirm with **Delete selected (N)** |
| Vendor cancelled or failed | "Still installed" — Bleep removes nothing and does not scan |
| Restart required | Bleep reports it and records the restart check; scan after rebooting |
| Force removal | Folder recycled, registration deleted, leftovers scanned; fully swept auto-closes |

> [!WARNING]
> **Force Removal** (`Shift+Del`) skips the publisher uninstaller and acts on every selected app in GUI multi-selection. Confirm with **Force remove now** — it yanks the verified installation folder, deletes the entry, then scans for leftovers. Back up app data first; use it only when you know what the app owns.
>
> Forced batch removal is also available via CLI `--force-batch --yes` and from the installer's uninstaller with **Force selected (N) (restart)**: checked items only, locked checked files scheduled for deletion on restart, unchecked items never deleted, `Software\Bleep\Recovery` protected in every scanned hive. The installer uninstall scan covers `HKLM` plus loaded `HKEY_USERS` SIDs and per-user Desktop / Start Menu Programs shortcuts, with conservative `{app}` preselection (only `bleep.exe` and `bleep-cli.exe` start checked).

## Automate it

`bleep-cli.exe` runs the same engine without a window. Exact app names are required for removal.

| Flag / env | What it does |
| --- | --- |
| `--help` / `--version` | Show usage or version |
| `--mode ultra-fast` | Scan tier (`ultra-fast` default, `fast`, `default`, `deep`) |
| `--json --no-color` | Machine-readable output, no ANSI escapes |
| `--batch "App Name"` | Pipe-separated exact-name batch; `--yes` required to execute |
| `--force-batch --yes` | Forced batch removal; skips vendor uninstallers, `--yes` required |
| `--purge NAME` | Force removal of a single named app |
| `--undo GUID` | Restore a quarantined folder from its recovery tag |
| `--dry-run` | Preflight without removing anything |
| `--screenshot-dir <dir>` | Render the deterministic documentation screenshots |
| `BLEEP_WORKERS=1..32` | Override automatic scan-worker count |

```powershell
.\bleep-cli.exe --mode ultra-fast --json --no-color
.\bleep-cli.exe --batch "App Name" --dry-run
.\bleep-cli.exe --batch "App Name" --force-batch --yes
.\bleep-cli.exe --purge "App Name" --dry-run
.\bleep-cli.exe --undo "{GUID}" --dry-run
```

**Read each result line:** batch exit code 0 means every applied line succeeded, not that every app was uninstalled. After a standard batch, Bleep re-scans each target and prints error-tier / possible-tier leftover counts; possible-tier items are never auto-deleted. Mutating portable, winget and undo runs append a JSONL audit line under the local application data log directory derived from the configured product name.

## Leftover surfaces

A leftover is anything belonging to the removed app that the uninstaller left behind. Scans read the registry live on every run — no inventory cache is shipped.

| Surface | What Bleep scans |
| --- | --- |
| **Files and folders** | Install-directory remnants and app-data traces |
| **Shortcuts** | Desktop, Start Menu and Startup links |
| **Registry** | Uninstall registration, App Paths, Classes and Installer data |
| **Services and tasks** | App-owned Windows services and scheduled tasks |
| **Prefetch / MSI data** | Related Prefetch and MSI traces |
| **Rules** | Conservative built-in rules plus optional community packs (`--rules DIR`) |

A name match alone cannot prove ownership. Protected roots are never touched; possible-tier matches are visually marked for review.

## Safety and recovery

| Item | What Bleep does | Undo |
| --- | --- | --- |
| **Files, folders, shortcuts** | Requests removal through the Recycle Bin, one by one where possible | Recycle Bin until emptied |
| **Registry entries** | Backs up eligible entries before deletion | Restoring files does not restore the registry |
| **Services and tasks** | Stops/removes services, deletes tasks | No Recycle Bin undo |
| **Forced purges** | Quarantines then recycles installation folder; records under `Software\Bleep\Recovery` | Cannot undo a completed purge |

- **Confirmation-gated:** no leftover is deleted without **Delete selected (N)** plus a second-click confirmation.
- **Restore points:** opt-in and off by default; when enabled, force removal stops if a restore point cannot be taken.
- **Installer uninstaller:** only `bleep.exe` and `bleep-cli.exe` in `{app}` start checked; other files, directories and uncertain subkeys start unchecked and are never deleted. Offline profiles and redirected OneDrive-known-folder locations are not resolved separately.
- **Recovery protection:** `Software\Bleep\Recovery` records are protected in every scanned hive, including forced batch runs.
- **UI behavior:** native cleanup runs synchronously and may briefly block interaction.

> [!IMPORTANT]
> **Honest limits:** binaries are unsigned (`NotSigned`) and SmartScreen may warn. The interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and confirmation) and the interactive installer/uninstall pass on a disposable VM remain **untested**. Static inspection does not establish compatibility on every Windows configuration. Windows 11 Snap Layouts are deferred.
>
> **No backwards compatibility:** 0.1.0 is a clean re-release. There is no upgrade path, no support or migration for prior `bleed` 0.1.x, and old `Software\Bleed\Recovery` records are never read or migrated; past commits remain in git history only. GitHub tag and release `v0.1.0` are published at https://github.com/nathwn12/bleep/releases/tag/v0.1.0 (2027-01-01).

## Build it

| Prerequisite | Requirement |
| --- | --- |
| **PowerShell 7** | `pwsh` on `PATH` (`build.ps1` requires it) |
| **Blood** | 0.0.30 dependencies pinned via `refs/tags/v0.0.30` in `package.lock` |
| **Clang / LLVM** | `llvm-objcopy` and `llvm-strip` on `PATH` |
| **rcedit.exe** | Stamps PE version info and icon |
| **Inno Setup 6** | `ISCC` compiles `installer/bleep.iss` |

| Step | Command |
| --- | --- |
| Check | `blood check` |
| Lint | `blood lint` |
| Test | `blood test` (279 passed) |
| Sync identity | `pwsh -File .\sync-config.ps1` |
| Build portable | `pwsh -File .\build.ps1` |
| Build installer | `ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` |

```powershell
git clone https://github.com/nathwn12/bleep.git
Set-Location .\bleep
blood check
blood lint
blood test
pwsh -File .\build.ps1
ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss
& "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe" --mode ultra-fast --json
```

**Config-driven identity:** `bleep.conf` is the single source for name, version, publisher, description, AppId, registry key, mutex, executable names, icon and OS/architecture. `sync-config.ps1` and `build.ps1` regenerate `generated/identity.blood`, `generated/identity.h` + root `identity.h`, `generated/icon_embed.h` + root `icon_embed.h`, `generated/installer.inc.iss` and `package.blood`. No brand, version, AppId, registry key or path is hardcoded; edit `bleep.conf`, not generated files.

**Measured hashes and Authenticode status:** see [RELEASE.md](RELEASE.md) and [Artifact audit](docs/ARTIFACT-AUDIT.md).

## Documentation

| Area | Index |
| --- | --- |
| **Release** | [RELEASE.md](RELEASE.md) · [Release notes v0.1.0](docs/RELEASE-NOTES-v0.1.0.md) · [Artifact audit](docs/ARTIFACT-AUDIT.md) · [Release checklist](docs/RELEASE-CHECKLIST.md) |
| **Design** | [Design law](docs/DESIGN-LAW.md) · [Capabilities](docs/CAPABILITIES.md) · [Uninstallers](docs/UNINSTALLERS.md) · [Store apps](docs/APPX-NOTES.md) |
| **Development** | [Contributing](CONTRIBUTING.md) · [Rule schema](docs/RULE-SCHEMA.md) · [Performance](docs/PERFORMANCE.md) · [Roadmap](docs/ROADMAP.md) |

**Licenses:** [MIT](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Cinzel OFL (only Cinzel-Bold embedded)](assets/fonts/Cinzel-OFL.txt) · [Inter OFL (shipped, not embedded)](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono OFL (shipped, not embedded)](assets/fonts/IBMPlexMono-OFL.txt)
