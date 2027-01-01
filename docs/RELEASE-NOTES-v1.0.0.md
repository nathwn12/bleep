# Bleek 1.0.0

Bleek is a clean-room uninstaller for **Windows 10 1607 (build 14393)+ or Windows 11 x64**, written in Blood. Browse desktop and Store apps, run the publisher's uninstaller, then review and confirm the files, shortcuts and registry entries left behind.

> **Pre-publication status:** this is the prepared GitHub release body for `v1.0.0`. **No GitHub release, tag, repository rename or publish has happened yet** — everything is local and awaiting owner approval.

## No backwards compatibility

**Bleek 1.0.0 is a clean re-release under a new name and identity. It drops all support for previous `bleed` versions (0.1.x):** there is no upgrade path, no in-place upgrade, no legacy settings or recovery migration, and no compatibility guarantee with anything from the old `bleed` line. Historical commits remain in git history only. The facts below describe how 1.0.0 behaves on a machine that still has an old copy; they are **informational, not support or compatibility**.

- **Installer edition:** the new AppId is `{23D82AF3-F962-431C-9266-22AC35F17256}`. The 1.0.0 installer registers as a **separate installed product** and does not upgrade or replace a previous `bleed` install. Both entries can coexist in Settings → Apps; removing the old edition is a manual, unsupported cleanup.
- **Portable edition:** `bleek.exe` and `bleek-cli.exe` are standalone. There is no migration or interoperability with old portable copies — replace or delete the old executable yourself.
- **Recovery records:** the registry key is `Software\Bleek`, so recovery records live under `Software\Bleek\Recovery`, not `Software\Bleed\Recovery`. **1.0.0 never reads or migrates old records under `Software\Bleed\Recovery`.** Any folders quarantined by a previous version are still in the Recycle Bin and must be restored manually before emptying it (informational only; no guarantee of interoperability).

## Requirements and caveats

- **Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime).** `bleek.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable build enforces build >= 14393 on AMD64 at runtime via the native `osguard.c` guard (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but `osguard.c` requires AMD64 and the supported runtime is x64 only. 32-bit Windows and older builds are refused.
- **English-only interface and installer.**
- **Unsigned binaries (`NotSigned`).** Windows SmartScreen may warn on download or first run; there is no Authenticode signature or code-signing certificate.
- All product identity — name, version, publisher, description, AppId, registry key, mutex, executable names, icon and OS/architecture support — comes solely from `bleek.conf` through `sync-config.ps1`, which generates the identity files and installer include used by the build.

## Two editions

| Edition | Assets | How to use |
| --- | --- | --- |
| Portable | `Desktop\bleek\bleek.exe` (AMD64 Windows GUI), `Desktop\bleek\bleek-cli.exe` (AMD64 Windows CUI) | Run directly; no installation, scheduled task or startup entry. |
| Installer | `Desktop\bleek\bleek-setup-1.0.0.exe` (Inno Setup 6.7.4; i386 GUI stub with x64 payload) | Installs both executables and an optional desktop shortcut. Requires administrator privileges. Its uninstaller offers its own optional leftover scan and forced removal. |

## What's new in 1.0.0

- **Rebrand and single-source identity:** `bleek.conf` is the only place identity and version are defined; `sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss`, and syncs `package.blood`. No hardcoded brand, version, AppId, registry key or install path in source or build scripts. New Bleek icon (`assets/bleek.ico`, `assets/bleek-512.png`, `assets/bleek.svg`).
- **Optional in-depth leftover scan, on by default:** after the vendor uninstaller exits, Bleek can scan for remaining files, shortcuts, registry entries, services and scheduled tasks. The setting can be disabled. **All detected matches start selected, including possible-tier matches, which are visually marked.** Review the list, uncheck anything you want to keep, and click **Delete selected (N)** — **checked leftovers are never deleted automatically**; no item is deleted without that confirmation.
- **Forced batch removal:** GUI multi-select **Force Removal** (`Shift+Del`) acts on every selected program; CLI `--force-batch` requires `--yes` to execute; the installer's uninstaller offers **Force selected (N) (restart)** for checked items only. Forced removal skips the publisher uninstaller, sends the quarantined folder to the Recycle Bin and deletes the registration. Locked checked files can be scheduled for deletion on restart by the installer's forced option; **unchecked items are never deleted**.
- **Installer edition:** built from `installer/bleek.iss` including `generated/installer.inc.iss`, with an uninstall-time optional in-depth leftover scan (skippable), **Delete selected (N)** confirmation, **Force selected (N) (restart)**, and protection of `Software\Bleek\Recovery` records in every hive. Only the two installed executables in `{app}` start checked; other files/directories and uncertain subkeys start unchecked and are never deleted. The scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleek.exe`. Only currently loaded user hives and profile roots are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately.
- **Recovery protection:** `Software\Bleek\Recovery` records are protected by both editions and are never deleted by leftover cleanup.
- **Headless documentation capture:** `--screenshot-dir <dir>` renders `docs/screenshot.png` and `docs/about.png` from an 18-entry deterministic everyday public-app fixture (Discord, Spotify, Steam, Brave, Visual Studio Code, etc.) with fixed neutral versions, sizes and dates in a hidden window with no visible window or focus steal, no host paths or owner-specific data, and no removal, scan or trace. It does not count as owner-driven GUI verification.

## Safety and recovery limits

Force Removal skips the publisher uninstaller and can break applications. Back up important data first; Bleek cannot undo a completed purge. Files, folders and shortcuts are requested through the Recycle Bin (recoverable only until the bin is emptied), and eligible registry entries are backed up separately — restoring files does not restore the registry, services or scheduled tasks. The Windows restore-point preference is opt-in and off by default; when enabled, force removal stops if a restore point cannot be taken. Scheduled for deletion on restart is irreversible once Windows restarts. Native cleanup runs synchronously and may briefly block the UI.

## Verified and not yet verified

Final gate evidence for these exact assets: `blood check` ok; `blood lint` 0 errors / 0 warnings; `blood test` 279 passed / 0 failed / 0 refused; `build.ps1` ok; `ISCC` 0 warnings (Inno Setup 6.7.4); verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinel files survived, no lingering Recovery keys).

**Honest untested scenarios:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and **Delete selected (N)** flow) and an interactive installer/uninstall pass on a disposable Windows VM remain to be exercised. Static inspection does not establish compatibility on every Windows configuration.

## Assets (measured final build)

All three files are `NotSigned`. Digests are SHA-256 of the exact files built for this release.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `Desktop\bleek\bleek.exe` | 3,512,832 | `38EF5177EA99659292C8811BD739399F71FA5182FF85B1D90AB086BA9B25F62A` |
| `Desktop\bleek\bleek-cli.exe` | 3,512,832 | `5920EBB1F686D789874794A82E64D775A085B43C0F66FC16B4AE54B482EC2634` |
| `Desktop\bleek\bleek-setup-1.0.0.exe` | 3,476,676 | `2A33A924208A751C04913447A029FF1E3057CC96CBC00E66A2BD92F7B087A2EE` |

Full VersionInfo, PE architecture/subsystem and identity checks are in [Artifact audit](docs/ARTIFACT-AUDIT.md).

## Build and verify

```powershell
blood check
blood lint
blood test
pwsh -File .\build.ps1
ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss
$assets = @("$env:USERPROFILE\Desktop\bleek\bleek.exe", "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe", "$env:USERPROFILE\Desktop\bleek\bleek-setup-1.0.0.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
```

## Licenses

Bleek is MIT licensed: [LICENSE](LICENSE). Bundled/third-party notices: [Blood license](BLOOD-LICENSE.txt), [Cinzel OFL](assets/fonts/Cinzel-OFL.txt), [Inter OFL](assets/fonts/Inter-OFL.txt), [IBM Plex Mono OFL](assets/fonts/IBMPlexMono-OFL.txt). Only Cinzel-Bold is embedded in the app; Inter and IBM Plex Mono licenses are shipped in `assets/fonts/`, but those faces are not embedded.