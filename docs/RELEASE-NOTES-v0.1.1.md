# Bleep 0.1.1 (local release candidate)

> **Not yet published.** This is the local release-candidate notes for Bleep 0.1.1. The latest published release remains `v0.1.0` at https://github.com/nathwn12/bleep/releases/tag/v0.1.0 (published 2027-01-01).

Bleep is a clean-room uninstaller for **Windows 10 1607 (build 14393)+ or Windows 11 x64**, written in Blood. Browse desktop and Store apps, run the publisher's uninstaller, then review and confirm the files, shortcuts and registry entries left behind.

## Requirements and caveats

- **Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime).** `bleep.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable build enforces build >= 14393 on AMD64 at runtime via the native `native/osguard.c` guard (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but `native/osguard.c` requires AMD64 and the supported runtime is x64 only. 32-bit Windows and older builds are refused.
- **English-only interface and installer.**
- **Unsigned binaries (`NotSigned`).** Windows SmartScreen may warn on download or first run; there is no Authenticode signature or code-signing certificate.
- **No backwards compatibility with `bleed` 0.1.x:** keep the clean Bleep identity (`Software\Bleep\Recovery`, AppId `{23D82AF3-F962-431C-9266-22AC35F17256}`); never read or migrate old `Software\Bleed\Recovery` records.
- All product identity — name, version, publisher, description, AppId, registry key, mutex, executable names, icon and OS/architecture support — comes solely from `bleep.conf` through `scripts/sync-config.ps1`, which generates `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h` and `generated/installer.inc.iss` and syncs `package.blood`. Internal recovery value names and cleanup tags keep a stable `Bleep` prefix for compatibility.

## Two editions

| Edition | Local assets | How to use |
| --- | --- | --- |
| Portable | `Desktop\bleep\bleep.exe` (AMD64 Windows GUI), `Desktop\bleep\bleep-cli.exe` (AMD64 Windows CUI) | Run directly; no installation, scheduled task or startup entry. |
| Installer | `Desktop\bleep\bleep-setup.exe` (Inno Setup 6.7.4; i386 GUI stub with x64 payload) | Installs both executables and an optional desktop shortcut. Requires administrator privileges. Its uninstaller offers its own optional leftover scan and forced removal. |

## What's new in 0.1.1

- **Repository cleanup:** sources grouped under `src/` (UI modules in `src/ui/`), Win32 C sources and headers under `native/`, Blood test modules under `tests/`, build/config scripts under `scripts/`, and a repo workflow skill at `skills/bleep/SKILL.md`. Build payloads go to ignored `build\` and are delivered to `Desktop\bleep\`. `package.blood`, installer payload arguments, tests, docs and CI were updated to the new paths.
- **Single generated identity:** `generated/` is the only home for `identity.h` and `icon_embed.h` (root duplicate copies removed); native sources include them directly. `scripts/sync-config.ps1` validates numeric version/min_os, checks the configured icon exists, and writes the generator-relative `#embed` path. CI verifies sync leaves tracked files unchanged.
- **Banner fix:** the CLI banner now renders the configured display name and version instead of the stale `B L E E K` wordmark.
- **Stricter rule validation:** `safe_rule()` now rejects wildcards, `..` traversal, unknown environment tokens, relative/non-drive-absolute paths, UNC paths, non-allowed registry roots, protected paths and system/Microsoft/Classes/CLSID/Uninstall/RegisteredApplications/Run/RunOnce registry trees (plus Bleep's own key). `load_rules()` filtering is covered by regression tests.
- **Stricter winget id validation:** `--winget-uninstall` now accepts only documented ASCII letters, digits, `.`, `-` and `_` (rejecting shell/metacharacters) in both the Blood CLI parser and native helper.
- **Installer uninstaller fixes:** checked files, shortcuts and registry entries are processed before checked directories; directories are removed deepest-first only when empty after their checked children. Force-selected locked files remain writable for restart scheduling and original attributes are restored only if deletion is skipped or fails. Recovery-path protection is case-insensitive.
- **Report grammar fix:** the estimated-size caveat now says `1 app reports no size` instead of `1 apps report no size`.
- **Docs and skill refresh:** factual README/repository layout, updated AGENTS.md, release notes/audit/checklist, rule schema/contributing guidance and `skills/bleep/SKILL.md`.

## Safety and recovery limits

Force Removal skips the publisher uninstaller and can break applications. Back up important data first; Bleep cannot undo a completed purge. Files, folders and shortcuts are requested through the Recycle Bin (recoverable only until the bin is emptied), and eligible registry entries are backed up separately - restoring files does not restore the registry, services or scheduled tasks. The Windows restore-point preference is opt-in and off by default; when enabled, force removal stops if a restore point cannot be taken. Scheduled for deletion on restart is irreversible once Windows restarts. Native cleanup runs synchronously and may briefly block the UI. Checked leftovers are never deleted automatically; the user confirms via **Delete selected (N)** after reviewing.

## Verified and not yet verified

Final local gate evidence for these assets: `blood check` ok; `blood lint` 0 errors; `blood test` 282 passed / 0 failed / 0 refused; `scripts/build.ps1` ok; `ISCC` (Inno Setup 6.7.4) successful compile; readme-kit lint PASS; deterministic identity sync.

**Honest untested scenarios:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and **Delete selected (N)** flow) and an interactive installer/uninstall pass on a disposable Windows VM remain to be exercised. Static inspection does not establish compatibility on every Windows configuration.

## Assets (measured local candidate build)

All three files are `NotSigned`. Digests are SHA-256 of the exact local files built for this candidate.

| File | Bytes | SHA-256 |
| --- | ---: | --- |
| `Desktop\bleep\bleep.exe` | 3,517,952 | `9CC7B301682E4B3E2A7FA5409B00341A4FD9882F681551129A2637E543AFDAAE` |
| `Desktop\bleep\bleep-cli.exe` | 3,517,952 | `5D7EF90FDD9F09A2194721C8A7D549EA7B8823077B8A024A280EEF013CC6056E` |
| `Desktop\bleep\bleep-setup.exe` | 3,478,876 | `4D0D69C94F53548752FE26A6335EA07AD0A2CE601A0980B1989CA7FCC898C163` |

Full VersionInfo, PE architecture/subsystem and identity checks are in [Artifact audit](ARTIFACT-AUDIT.md).

## Build and verify

```powershell
blood check
blood lint
blood test
pwsh -File .\scripts\sync-config.ps1
pwsh -File .\scripts\build.ps1
ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss
node readme-kit/readme-kit.mjs lint .
$assets = @("$env:USERPROFILE\Desktop\bleep\bleep.exe", "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe", "$env:USERPROFILE\Desktop\bleep\bleep-setup.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
```

## Licenses

Bleep is MIT licensed: [LICENSE](../LICENSE). Bundled/third-party notices: [Blood license](../BLOOD-LICENSE.txt), [Cinzel OFL](../assets/fonts/Cinzel-OFL.txt), [Inter OFL](../assets/fonts/Inter-OFL.txt), [IBM Plex Mono OFL](../assets/fonts/IBMPlexMono-OFL.txt). Only Cinzel-Bold is embedded in the app; Inter and IBM Plex Mono licenses are shipped in `assets/fonts/`, but those faces are not embedded.
