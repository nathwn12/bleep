# Bleep 0.1.1 release candidate

> **Status:** locally built and verified release candidate. Not committed, pushed, tagged or published. The latest published release remains [v0.1.0](https://github.com/nathwn12/bleep/releases/tag/v0.1.0) (2027-01-01).

For **Windows 10 1607 (build 14393)+ or Windows 11 x64** (AMD64 runtime). `bleep.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition enforces build >= 14393 on AMD64 at runtime via `native/osguard.c` (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but `native/osguard.c` requires AMD64 and the supported runtime is x64 only. The interface is English-only and both editions are **unsigned (`NotSigned`)** — SmartScreen may warn.

Two editions ship from the same code, with product identity and version taken solely from `bleep.conf` via `scripts/sync-config.ps1` (generated `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h`, `generated/installer.inc.iss` and synced `package.blood` identity fields; no duplicate root headers). Internal recovery record value names and cleanup tags keep a stable `Bleep` prefix for compatibility, not as a second identity source.

- **Portable:** `build\bleep.exe` (AMD64 Windows GUI) and `build\bleep-cli.exe` (AMD64 Windows CUI), copied to `Desktop\bleep\` by `pwsh -File .\scripts\build.ps1` — run directly, no installation, scheduled task or startup entry.
- **Installer:** `Desktop\bleep\bleep-setup.exe` — built with Inno Setup 6.7.4 from `installer\bleep.iss` (which includes `generated/installer.inc.iss`) using `ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss`, installs both executables and offers an optional desktop shortcut. Its uninstaller offers an **optional in-depth leftover scan** (skippable), explicit **Delete selected (N)** confirmation before any checked leftover is removed, checked-only **Force selected (N) (restart)** with locked checked-file deletion scheduled on restart, and protection of `Software\Bleep\Recovery` records in every hive. **Unchecked items are never deleted**: only `bleep.exe` and `bleep-cli.exe` in `{app}` start checked, other files/directories (possible user data) start unchecked, and the scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleep.exe`. Checked directories are removed only when empty after their checked children. Only currently loaded user hives and profile roots are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately.

<p align="center"><img src="docs/screenshot.png" width="640" alt="Bleep main window"></p>

## Measured local candidate artifacts

| File | Bytes | SHA-256 | Authenticode |
| --- | ---: | --- | --- |
| `Desktop\bleep\bleep.exe` | 3,517,952 | `9CC7B301682E4B3E2A7FA5409B00341A4FD9882F681551129A2637E543AFDAAE` | `NotSigned` |
| `Desktop\bleep\bleep-cli.exe` | 3,517,952 | `5D7EF90FDD9F09A2194721C8A7D549EA7B8823077B8A024A280EEF013CC6056E` | `NotSigned` |
| `Desktop\bleep\bleep-setup.exe` | 3,478,876 | `4D0D69C94F53548752FE26A6335EA07AD0A2CE601A0980B1989CA7FCC898C163` | `NotSigned` |

Documentation capture (unchanged from v0.1.0): `docs/screenshot.png` (113,410 B, `16477115A3D1374A43CA564B19EECD764B47EB52DC70FD071A006DC2601CCA77`). VersionInfo, PE details and the config-driven identity check are in [Artifact audit](docs/ARTIFACT-AUDIT.md). The v0.1.0 release notes remain in [Release notes v0.1.0](docs/RELEASE-NOTES-v0.1.0.md); the local candidate notes are in [Release notes v0.1.1](docs/RELEASE-NOTES-v0.1.1.md).

## No backwards compatibility with `bleed`

**Bleep 0.1.x drops all support for previous `bleed` versions (0.1.x).** There is no upgrade path, no in-place upgrade from `bleed`, no migration of legacy settings or recovery keys, and no support for prior `bleed` releases; past commits remain in git history only. The following facts are **informational, not support or compatibility**:

- The installer's AppId is `{23D82AF3-F962-431C-9266-22AC35F17256}`, so the Bleep installer edition registers separately rather than upgrading an old `bleed` install. Removing the old edition is a manual, unsupported cleanup.
- Portable copies are standalone — replace or delete the old executable yourself; nothing is migrated.
- Recovery records live under `Software\Bleep\Recovery`, not `Software\Bleed\Recovery`. **Bleep 0.1.x never reads or migrates old `Software\Bleed\Recovery` records**; restore any still-quarantined folders from the Recycle Bin manually before emptying it.

## First run

Select an app and press **Enter** to open the Action menu, then choose **Uninstall**. The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, after the uninstaller exits, Bleep scans for leftovers. **All detected matches start selected, including possible matches.** Uncheck anything you want to keep, then choose **Delete selected (N)** beside **Close** — **checked leftovers are never deleted automatically**; no item is deleted without that confirmation after reviewing. Cleanup runs without individual prompts once confirmed.

**Force Removal** (`Shift+Del`) skips the publisher uninstaller and acts on every selected app in the GUI multi-selection. Forced batch removal is also available from the CLI with `--force-batch` (`--yes` is required to execute) and from the installer's own uninstaller with **Force selected (N) (restart)** (checked items only; locked checked files scheduled for deletion on restart; **unchecked items are never deleted**, `Software\Bleep\Recovery` records preserved in every hive). It sends the quarantined folder to the Recycle Bin. Back up important data first. Bleep cannot undo a completed purge. Registry backups are separate from recycled files; services and tasks may need to be recreated.

## Verification

Reproduce the measurements from the local release assets:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleep\bleep.exe", "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe", "$env:USERPROFILE\Desktop\bleep\bleep-setup.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleep\bleep.exe"
```

Final local gate evidence for the 0.1.1 candidate: `blood check` ok; `blood lint` exit 0 (advice only, no errors); `blood test` 282 passed / 0 failed / 0 refused; `scripts/sync-config.ps1` and `scripts/build.ps1` ok; `ISCC` (Inno Setup 6.7.4) successful compile of `installer/bleep.iss`; readme-kit lint PASS for README.md. A 50 ms timer gives the window time to repaint before synchronous cleanup.

**Honest limitations:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and confirmation) and the interactive installer/uninstall pass on a disposable VM have not been exercised. Static inspection does not establish compatibility on every Windows configuration. See [Release checklist](docs/RELEASE-CHECKLIST.md).

[MIT license](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Embedded Cinzel-Bold font license](assets/fonts/Cinzel-OFL.txt) · [Inter font license (shipped, not embedded)](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono font license (shipped, not embedded)](assets/fonts/IBMPlexMono-OFL.txt) (only Cinzel-Bold is embedded in the app)
