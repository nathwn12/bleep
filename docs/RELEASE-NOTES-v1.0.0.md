# Bleek 1.0.0

Bleek is a clean-room uninstaller for **Windows 10/11 x64**, written in Blood. Browse desktop and Store apps, run the publisher's uninstaller, then review and confirm the files, shortcuts and registry entries left behind.

> **Pre-publication status:** this is the prepared GitHub release body for `v1.0.0`. **No GitHub release, tag, repository rename or publish has happened yet** — everything is local and awaiting owner approval.

## Renaming from `bleed` to `bleek`

The project is moving from `nathwn12/bleed` to `nathwn12/bleek`. Existing `bleed` users should note:

- **Installer edition:** the new AppId is `{23D82AF3-F962-431C-9266-22AC35F17256}`. Because the AppId changed, the 1.0.0 installer registers as a **separate installed product** instead of upgrading the previous edition in place. Both entries can coexist in Settings → Apps; uninstall the old edition yourself if you do not want it.
- **Portable edition:** `bleek.exe` and `bleek-cli.exe` need **no migration**. Replace or delete the old portable copy; no installer or registration is involved.
- **Recovery records:** the registry key moved from `Software\Bleed` to `Software\Bleek`, so recovery records now live under `Software\Bleek\Recovery` instead of `Software\Bleed\Recovery`. **Old records under `Software\Bleed\Recovery` are not auto-migrated.** Any folders quarantined by the previous edition are still in the Recycle Bin and must be restored manually before emptying it; recovery metadata left under `Software\Bleed\Recovery` is not read by 1.0.0.

## Requirements and caveats

- **Windows 10/11 x64 only.** The installer enforces `MinVersion=10.0` and `ArchitecturesAllowed=x64compatible`; the portable build enforces Windows 10+ x64 at runtime via the native `osguard.c` guard. 32-bit Windows and older versions are refused.
- **English-only interface and installer.**
- **Unsigned binaries (`NotSigned`).** Windows SmartScreen may warn on download or first run; there is no Authenticode signature or code-signing certificate.
- All product identity — name, version, publisher, description, AppId, registry key, mutex, executable names, icon and OS/architecture support — comes solely from `bleek.conf` through `sync-config.ps1`, which generates the identity files and installer include used by the build.

## Two editions

| Edition | Assets | How to use |
| --- | --- | --- |
| Portable | `bleek.exe` (AMD64 Windows GUI), `bleek-cli.exe` (AMD64 Windows CUI) | Run directly; no installation, scheduled task or startup entry. |
| Installer | `bleek-setup-1.0.0.exe` (Inno Setup 6.7.4; i386 GUI stub with x64 payload) | Installs both executables and an optional desktop shortcut. Requires administrator privileges. Its uninstaller offers its own optional leftover scan and forced removal. |

## What's new in 1.0.0

- **Rebrand and single-source identity:** `bleek.conf` is the only place identity and version are defined; `sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss`, and syncs `package.blood`. No hardcoded brand, version, AppId, registry key or install path in source or build scripts. New Bleek icon (`assets/bleek.ico`, `assets/bleek-512.png`, `assets/bleek.svg`).
- **Optional in-depth leftover scan, on by default:** after the vendor uninstaller exits, Bleek can scan for remaining files, shortcuts, registry entries, services and scheduled tasks. The setting can be disabled. **All detected matches start selected, including possible-tier matches, which are visually marked.** Review the list, uncheck anything you want to keep, and click **Delete selected (N)** — **checked leftovers are never deleted automatically**; no item is deleted without that confirmation.
- **Forced batch removal:** GUI multi-select **Force Removal** (`Shift+Del`) acts on every selected program; CLI `--force-batch` requires `--yes` to execute; the installer's uninstaller offers **Force remove all**. Forced removal skips the publisher uninstaller, sends the quarantined folder to the Recycle Bin and deletes the registration. Locked files can be scheduled for deletion on restart by the installer's forced option.
- **Installer edition:** built from `installer/bleek.iss` including `generated/installer.inc.iss`, with an uninstall-time optional in-depth leftover scan (skippable), **Delete selected (N)** confirmation, **Force remove all**, and protection of `Software\Bleek\Recovery` records. Verified items start checked; uncertain subdirectories and subkeys start unchecked.
- **Recovery protection:** `Software\Bleek\Recovery` records are protected by both editions and are never deleted by leftover cleanup.

## Safety and recovery limits

Force Removal skips the publisher uninstaller and can break applications. Back up important data first; Bleek cannot undo a completed purge. Files, folders and shortcuts are requested through the Recycle Bin (recoverable only until the bin is emptied), and eligible registry entries are backed up separately — restoring files does not restore the registry, services or scheduled tasks. The Windows restore-point preference is opt-in and off by default; when enabled, force removal stops if a restore point cannot be taken. Scheduled for deletion on restart is irreversible once Windows restarts. Native cleanup runs synchronously and may briefly block the UI.

## Verified and not yet verified

Final gate evidence for these exact assets: `blood check` ok; `blood lint` 0 errors / 0 warnings; `blood test` 268 passed / 0 failed / 0 refused; `build.ps1` ok; `ISCC` 0 warnings (Inno Setup 6.7.4); verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinel files survived, no lingering Recovery keys).

**Honest untested scenarios:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and **Delete selected (N)** flow) and an interactive installer/uninstall pass on a disposable Windows VM remain to be exercised. Static inspection does not establish compatibility on every Windows configuration.

## Assets (measured final build)

All three files are `NotSigned`. Digests are SHA-256 of the exact files built for this release.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `bleek.exe` | 3,418,624 | `48CF92F7DCD9CAA602E1E69BA25BCB946EFACEB433053490A27EA2E995F69E5F` |
| `bleek-cli.exe` | 3,418,624 | `017ECB7AC393F54BB2A65B43777D6685DCBFD1D1119C771CD4C351005250A514` |
| `bleek-setup-1.0.0.exe` | 3,409,218 | `DC15579242B383E6AD4F42D2937FB2D94FCB4130F6CDCF69600698EDDB58D9CA` |

Full VersionInfo, PE architecture/subsystem and identity checks are in [Artifact audit](docs/ARTIFACT-AUDIT.md).

## Build and verify

```powershell
blood check
blood lint
blood test
pwsh -File .\build.ps1
ISCC /DPayloadDir=.. installer\bleek.iss
Get-FileHash .\bleek.exe, .\bleek-cli.exe, .\bleek-setup-1.0.0.exe -Algorithm SHA256
Get-Item .\bleek.exe, .\bleek-cli.exe, .\bleek-setup-1.0.0.exe | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature .\bleek.exe, .\bleek-cli.exe, .\bleek-setup-1.0.0.exe | Select-Object Path, Status
```

## Licenses

Bleek is MIT licensed: [LICENSE](LICENSE). Bundled/third-party notices: [Blood license](BLOOD-LICENSE.txt), [Cinzel OFL](assets/fonts/Cinzel-OFL.txt), [Inter OFL](assets/fonts/Inter-OFL.txt), [IBM Plex Mono OFL](assets/fonts/IBMPlexMono-OFL.txt).