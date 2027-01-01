<div align="center">
  <img src="assets/bleek-banner.png" alt="Bleek - clean-room Windows uninstaller" width="960">
  <h1>Bleek</h1>
  <p><strong>Uninstall desktop and Store apps, then review every leftover before anything is deleted.</strong></p>
  <p><img src="https://img.shields.io/badge/version-v1.0.0-F9726E" alt="Version"> <img src="https://img.shields.io/badge/Windows-10%201607%20(14393)%2B%20%2F%2011%20x64-170F12" alt="Platform"> <img src="https://img.shields.io/badge/license-MIT-FFF0EA" alt="License"> <img src="https://img.shields.io/badge/signature-unsigned-F9726E" alt="Signature"></p>
  <p>
    <a href="#quick-start">Quick Start</a> •
    <a href="#use-it">Use it</a> •
    <a href="#automate-it">Automate it</a> •
    <a href="#build-it">Build it</a> •
    <a href="#safety-and-recovery">Safety</a> •
    <a href="#documentation">Docs</a>
  </p>
</div>

<p align="center"><img src="docs/screenshot.png" width="604" alt="Bleek main window"></p>
<p align="center"><em>Deterministic documentation capture: 18 everyday-Windows fixture rows rendered with real public brand-style app icons (no owner apps, paths, or usernames), captured headlessly via <code>bleek.exe --screenshot-dir &lt;dir&gt;</code> in a hidden window without focus steal. This documentation capture does NOT count as owner-driven GUI verification (<a href="docs/DESIGN-LAW.md">DESIGN-LAW</a> Law 4).</em></p>

## Quick Start

Pick your path:

| Path | Goal | Jump to |
| --- | --- | --- |
| **Use it** | Remove an app in the GUI and review leftovers | [Use it](#use-it) |
| **Automate it** | Scan, batch, force-remove or undo from the console | [Automate it](#automate-it) |
| **Build it** | Compile from source and check the artifacts | [Build it](#build-it) |

Local test builds put all three 1.0.0 artifacts together in `Desktop\bleek\`:

```powershell
& "$env:USERPROFILE\Desktop\bleek\bleek.exe"
& "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe" --help
```

**Platform:** Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime). English-only, **unsigned (`NotSigned`)** — SmartScreen may warn.

## Use it

| Edition | Files in `Desktop\bleek\` | How to run | Notes |
| --- | --- | --- | --- |
| **Portable** | `bleek.exe` (GUI), `bleek-cli.exe` (console) | Run directly | No installation, scheduled task or startup entry. |
| **Installer** | `bleek-setup-1.0.0.exe` | Run setup (admin) | Installs both executables, offers an optional desktop shortcut; its uninstaller has its own leftover scan. |

**Remove an app:**

1. Launch `bleek.exe`. Type part of a name in the footer search box (or just start typing) to filter desktop and Store apps.
2. Right-click an app → **Uninstall**, or press **Enter** / **F10** to open the Action menu. **Ctrl+click** toggles entries; **Shift+click** selects a range.
3. After the publisher uninstaller exits, the optional **in-depth leftover scan** runs. Toggle it with **View → Auto scan: on/off** (default on, persisted). All matches start selected; possible-tier matches are visually marked.
4. Uncheck anything you want to keep, then click **Delete selected (N)** beside **Close** and click again to confirm. **Checked leftovers are never deleted automatically.**

| Outcome | What you see |
| --- | --- |
| Vendor finished, nothing detected | Dialog closes; status reads "removed — nothing detected left behind" |
| Vendor finished, leftovers found | Review list; uncheck what to keep, then confirm with **Delete selected (N)** |
| Vendor cancelled or failed | "Still installed" — Bleek removes nothing and does not scan |
| Restart required | Bleek reports it and records the restart check; scan after rebooting |
| Force removal | Folder recycled, registration deleted, leftovers scanned; fully swept auto-closes |

> [!WARNING]
> **Force Removal** (`Shift+Del`) skips the publisher uninstaller and acts on every selected app in GUI multi-selection. Confirm with **Force remove now** — it yanks the verified installation folder, deletes the entry, then scans for leftovers. Back up app data first; use it only when you know what the app owns.
>
> Forced batch removal is also available via CLI `--force-batch --yes` and from the installer's uninstaller with **Force selected (N) (restart)**: checked items only, locked checked files scheduled for deletion on restart, unchecked items never deleted, `Software\Bleek\Recovery` protected in every scanned hive. The installer uninstall scan covers `HKLM` plus loaded `HKEY_USERS` SIDs and per-user Desktop / Start Menu Programs shortcuts, with conservative `{app}` preselection (only `bleek.exe` and `bleek-cli.exe` start checked).

## Automate it

`bleek-cli.exe` runs the same engine without a window. Exact app names are required for removal.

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
| `BLEEK_WORKERS=1..32` | Override automatic scan-worker count |

```powershell
.\bleek-cli.exe --mode ultra-fast --json --no-color
.\bleek-cli.exe --batch "App Name" --dry-run
.\bleek-cli.exe --batch "App Name" --force-batch --yes
.\bleek-cli.exe --purge "App Name" --dry-run
.\bleek-cli.exe --undo "{GUID}" --dry-run
```

**Read each result line:** batch exit code 0 means every applied line succeeded, not that every app was uninstalled. After a standard batch, Bleek re-scans each target and prints error-tier / possible-tier leftover counts; possible-tier items are never auto-deleted. Mutating portable, winget and undo runs append a JSONL audit line under the local application data log directory derived from the configured product name.

## Leftover surfaces

A leftover is anything belonging to the removed app that the uninstaller left behind. Scans read the registry live on every run — no inventory cache is shipped.

| Surface | What Bleek scans |
| --- | --- |
| **Files and folders** | Install-directory remnants and app-data traces |
| **Shortcuts** | Desktop, Start Menu and Startup links |
| **Registry** | Uninstall registration, App Paths, Classes and Installer data |
| **Services and tasks** | App-owned Windows services and scheduled tasks |
| **Prefetch / MSI data** | Related Prefetch and MSI traces |
| **Rules** | Conservative built-in rules plus optional community packs (`--rules DIR`) |

A name match alone cannot prove ownership. Protected roots are never touched; possible-tier matches are visually marked for review.

## Safety and recovery

| Item | What Bleek does | Undo |
| --- | --- | --- |
| **Files, folders, shortcuts** | Requests removal through the Recycle Bin, one by one where possible | Recycle Bin until emptied |
| **Registry entries** | Backs up eligible entries before deletion | Restoring files does not restore the registry |
| **Services and tasks** | Stops/removes services, deletes tasks | No Recycle Bin undo |
| **Forced purges** | Quarantines then recycles installation folder; records under `Software\Bleek\Recovery` | Cannot undo a completed purge |

- **Confirmation-gated:** no leftover is deleted without **Delete selected (N)** plus a second-click confirmation.
- **Restore points:** opt-in and off by default; when enabled, force removal stops if a restore point cannot be taken.
- **Installer uninstaller:** only `bleek.exe` and `bleek-cli.exe` in `{app}` start checked; other files, directories and uncertain subkeys start unchecked and are never deleted. Offline profiles and redirected OneDrive-known-folder locations are not resolved separately.
- **Recovery protection:** `Software\Bleek\Recovery` records are protected in every scanned hive, including forced batch runs.
- **UI behavior:** native cleanup runs synchronously and may briefly block interaction.

> [!IMPORTANT]
> **Honest limits:** binaries are unsigned (`NotSigned`) and SmartScreen may warn. The interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and confirmation) and the interactive installer/uninstall pass on a disposable VM remain **untested**. Static inspection does not establish compatibility on every Windows configuration. Windows 11 Snap Layouts are deferred.
>
> **No backwards compatibility:** 1.0.0 is a clean re-release. There is no upgrade path, no support or migration for prior `bleed` 0.1.x, and old `Software\Bleed\Recovery` records are never read or migrated; past commits remain in git history only. **No GitHub release, tag or publish has happened yet** — awaiting owner approval.

## Build it

| Prerequisite | Requirement |
| --- | --- |
| **PowerShell 7** | `pwsh` on `PATH` (`build.ps1` requires it) |
| **Blood** | 0.0.30 dependencies pinned via `refs/tags/v0.0.30` in `package.lock` |
| **Clang / LLVM** | `llvm-objcopy` and `llvm-strip` on `PATH` |
| **rcedit.exe** | Stamps PE version info and icon |
| **Inno Setup 6** | `ISCC` compiles `installer/bleek.iss` |

| Step | Command |
| --- | --- |
| Check | `blood check` |
| Lint | `blood lint` |
| Test | `blood test` (279 passed) |
| Sync identity | `pwsh -File .\sync-config.ps1` |
| Build portable | `pwsh -File .\build.ps1` |
| Build installer | `ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss` |

```powershell
git clone https://github.com/nathwn12/bleek.git
Set-Location .\bleek
blood check
blood lint
blood test
pwsh -File .\build.ps1
ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss
& "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe" --mode ultra-fast --json
```

**Config-driven identity:** `bleek.conf` is the single source for name, version, publisher, description, AppId, registry key, mutex, executable names, icon and OS/architecture. `sync-config.ps1` and `build.ps1` regenerate `generated/identity.blood`, `generated/identity.h` + root `identity.h`, `generated/icon_embed.h` + root `icon_embed.h`, `generated/installer.inc.iss` and `package.blood`. No brand, version, AppId, registry key or path is hardcoded; edit `bleek.conf`, not generated files.

**Measured hashes and Authenticode status:** see [RELEASE.md](RELEASE.md) and [Artifact audit](docs/ARTIFACT-AUDIT.md).

## Documentation

| Area | Index |
| --- | --- |
| **Release** | [RELEASE.md](RELEASE.md) · [Release notes v1.0.0](docs/RELEASE-NOTES-v1.0.0.md) · [Artifact audit](docs/ARTIFACT-AUDIT.md) · [Release checklist](docs/RELEASE-CHECKLIST.md) |
| **Design** | [Design law](docs/DESIGN-LAW.md) · [Capabilities](docs/CAPABILITIES.md) · [Uninstallers](docs/UNINSTALLERS.md) · [Store apps](docs/APPX-NOTES.md) |
| **Development** | [Contributing](CONTRIBUTING.md) · [Rule schema](docs/RULE-SCHEMA.md) · [Performance](docs/PERFORMANCE.md) · [Roadmap](docs/ROADMAP.md) |

**Licenses:** [MIT](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Cinzel OFL (only Cinzel-Bold embedded)](assets/fonts/Cinzel-OFL.txt) · [Inter OFL (shipped, not embedded)](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono OFL (shipped, not embedded)](assets/fonts/IBMPlexMono-OFL.txt)
