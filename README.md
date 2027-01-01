<p align="center"><img src="assets/bleed-512.png" width="112" alt=""></p>

# Bleed

A portable uninstaller for Windows 10 and 11 x64. Browse desktop and Store apps, run an uninstaller, then review the files, shortcuts and registry entries it left behind.

**[Download bleed.exe](https://github.com/nathwn12/bleed/releases/download/v0.1.1/bleed.exe)** · [Release notes](RELEASE.md) · [Verification](docs/ARTIFACT-AUDIT.md)

English · Unsigned · Windows 10/11 x64

The desktop list skips entries Windows marks as system components and MSI products without a program listing. **View → Show hidden entries** includes both for this session. The CLI still scans the full inventory.

## Remove an app

1. Run `bleed.exe`. Type part of an app name in the footer search box (or just start typing) to find it.
2. Right-click the app and choose **Uninstall**, or use **Action → Uninstall**. **Enter** or **F10** opens the same menu for the selected app.
3. If leftovers appear, expand folders and review the paths. **All detected matches start selected; possible-tier matches are visually marked.** Clear anything you want to keep.
4. Choose **Delete selected (N)** beside **Close** (click again to confirm). The button shows progress while deleting. Closing the summary requires no further cleanup action.

> [!WARNING]
> **Force Removal** (`Shift+Del`) skips the publisher uninstaller. Click **Force remove now** to confirm — that click yanks the verified installation folder, deletes the entry, then scans for leftovers. Back up app data first. Use this option only when you understand what the app owns. **Ctrl+click** toggles programs in the selection and **Shift+click** selects a range; Force Removal then acts on every selected program (the batch buttons show the count), while standard Uninstall always acts on the single selected program.

## What counts as a leftover

A leftover is anything belonging to the removed app that the uninstaller left behind. Bleed scans for:

- **Files and folders** — install-directory remnants and app-data traces
- **Shortcuts** — Desktop, Start Menu and Startup links
- **Registry entries** — uninstall registration, App Paths, Classes and Installer data
- **Services and scheduled tasks** belonging to the app

How each ending reads in the UI:

| Ending | What you see |
| --- | --- |
| Vendor finished, nothing detected | Dialog closes itself; status reads "removed — nothing detected left behind" |
| Vendor finished, leftovers found | Leftovers clean automatically; any remainder waits in Review leftovers |
| Vendor cancelled or failed | "Still installed" — bleed removes nothing and does not scan |
| Restart required | Bleed says so and records the restart check; scan after rebooting |
| Force removal | Folder recycled directly, entry deleted, leftovers scanned; fully swept auto-closes as above |

## What can be recovered?

| Item | What Bleed does |
| --- | --- |
| Files, folders and shortcuts | Requests removal through the Recycle Bin. Check the bin before relying on recovery. |
| Registry entries | Backs up eligible entries before deletion. Restoring files does not restore the registry. |
| Services and scheduled tasks | Stops and removes services and deletes tasks. These changes have no Recycle Bin undo. |

Force-removed folders go straight to the Recycle Bin (recoverable until emptied); the restore-point preference is opt-in and off by default — with it on, a Windows restore point is taken first and force removal stops if that fails. Native cleanup runs synchronously and may briefly block interaction. The removal flow was tested end-to-end with a disposable per-user test app over the CLI (standard and force removal); see [Measurements](docs/10WH.md). Live GUI interaction remains to be exercised interactively.

## Command line

Removal also runs without the window (exact app names):

```powershell
.\bleed.exe --batch "App Name" --yes
.\bleed.exe --batch "App Name" --force-batch --yes
.\bleed.exe --batch "App Name" --silent --yes
.\bleed.exe --portable "D:\Tools\App" --dry-run
.\bleed.exe --winget-uninstall Publisher.App --dry-run
.\bleed.exe --undo "{GUID}" --dry-run
```

`--portable` recycles an explicit folder with no registration (protected roots and shared folders are refused; services/tasks cannot be undone). `--silent` prefers each app's registered `QuietUninstallString`; the batch preview label says which apps fall back to interactive. `--winget-uninstall` runs the System32 `winget.exe` with an exact id. `--undo TAG` restores a quarantined folder from its recovery record in a later session. Mutating portable/winget/undo runs append a JSONL audit line under `%LOCALAPPDATA%\Bleed\logs\`. After a standard batch, Bleed re-scans each target and prints error-tier/possible-tier leftover counts; possible-tier items are never auto-deleted.

## Build and test

Prerequisites on Windows 10/11 x64, all on `PATH`:

- PowerShell 7 (`pwsh`) — `build.ps1` requires it.
- [Blood](https://github.com/anomalyco/blood) 0.0.25 (`blood --version` reports it; dependencies are pinned in `package.lock` to `refs/tags/v0.0.25`).
- Clang and LLVM tools used by the build: `llvm-objcopy` and `llvm-strip` (the repo pins no Clang/LLVM version).
- `rcedit.exe` (stamps the PE version and icon).

From a clean copy of the repo:

```powershell
git clone https://github.com/nathwn12/bleed.git
Set-Location .\bleed
blood check
blood lint
blood test
pwsh -File .\build.ps1
```

Expected results: `blood test` reports all tests passing; the build writes the portable GUI executable `bleed.exe` and the console build `bleed-cli.exe` in the repo root, stamped with the version from `theme.blood` (`VERSION`). `build.ps1` makes no source edits other than syncing the `version` field in `package.blood` from `theme.blood` (a no-op when they already match), so a clean copy builds without hidden package edits.

Smoke-check the console build:

```powershell
.\bleed-cli.exe --help
.\bleed-cli.exe --mode ultra-fast --json
```

## Documentation

| Start here | Guides |
| --- | --- |
| Using Bleed | [Design law](docs/DESIGN-LAW.md) · [Capabilities](docs/CAPABILITIES.md) · [Uninstallers](docs/UNINSTALLERS.md) · [Store apps](docs/APPX-NOTES.md) |
| Release evidence | [Changelog](CHANGELOG.md) · [Measurements](docs/10WH.md) · [Checklist](docs/RELEASE-CHECKLIST.md) |
| Development | [Contributing](CONTRIBUTING.md) · [Rule schema](docs/RULE-SCHEMA.md) · [Performance](docs/PERFORMANCE.md) · [Roadmap](docs/ROADMAP.md) |

[MIT license](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Embedded Cinzel font license](assets/fonts/Cinzel-OFL.txt) · [Embedded Inter font license](assets/fonts/Inter-OFL.txt) · [Embedded IBM Plex Mono font license](assets/fonts/IBMPlexMono-OFL.txt)
