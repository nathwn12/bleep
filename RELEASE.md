# Bleek 1.0.0

For **Windows 10 1607 (build 14393)+ or Windows 11 x64** (AMD64 runtime). `bleek.conf` sets `min_os = "10.0.14393"`; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition enforces build >= 14393 on AMD64 at runtime via the native `osguard.c` guard (refusing non-AMD64 with a clear message). `ArchitecturesAllowed=x64compatible` permits ARM64-with-x64-emulation installs, but `osguard.c` requires AMD64 and the supported runtime is x64 only. The interface is English-only and both editions are **unsigned (`NotSigned`)** — SmartScreen may warn.

Two editions ship from the same code, with all product identity and version taken solely from `bleek.conf` via `sync-config.ps1` (generated `identity.blood`, `identity.h`, a root `identity.h` copy and `installer.inc.iss`; no hardcoded brand, version, AppId, registry key or path):

- **Portable:** `Desktop\bleek\bleek.exe` (AMD64 Windows GUI) and `Desktop\bleek\bleek-cli.exe` (AMD64 Windows CUI) — run directly, no installation, scheduled task or startup entry.
- **Installer:** `Desktop\bleek\bleek-setup-1.0.0.exe` — built with Inno Setup 6.7.4 from `installer/bleek.iss` (which includes `generated/installer.inc.iss`), installs both executables and offers an optional desktop shortcut. Its uninstaller offers an **optional in-depth leftover scan** (skippable), explicit **Delete selected (N)** confirmation before any checked leftover is removed, checked-only **Force selected (N) (restart)** with locked checked-file deletion scheduled on restart, and protection of `Software\Bleek\Recovery` records in every hive. **Unchecked items are never deleted**: only `bleek.exe` and `bleek-cli.exe` in `{app}` start checked, other files/directories (possible user data) start unchecked, and the scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleek.exe`. Only currently loaded user hives and profile roots are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately.

<p align="center"><img src="docs/screenshot.png" width="640" alt="Bleek main window"></p>
<p align="center"><img src="docs/about.png" width="380" alt="About Bleek"></p>

## Measured final artifacts

| File | Bytes | SHA-256 | Authenticode |
| --- | ---: | --- | --- |
| `Desktop\bleek\bleek.exe` | 3,455,488 | `5DC162EB80F8890E2DC605A28812F6E61B73477BD94B860CB9E0587C44D0BAE7` | `NotSigned` |
| `Desktop\bleek\bleek-cli.exe` | 3,455,488 | `667009BD35E896E96FE0F4C41E4F2199C977F329EF5A8D5B9F420D04279EC0E6` | `NotSigned` |
| `Desktop\bleek\bleek-setup-1.0.0.exe` | 3,424,288 | `EFB72BDEA28E6D56C5EC6497C1EDD978807DF53C27A59F8D114527C956CF8641` | `NotSigned` |

Documentation captures (measured): `docs/screenshot.png` (108,159 B, `F96B9D5CD68F775AD2C44B28AF2CAB96E9647AE56824411534B75CBFF06DA788`) and `docs/about.png` (13,442 B, `526E26FB8D8688703B39D37F7C8B71C7980A616D410A1E7B185A793439B29EEF`). VersionInfo, PE details and the config-driven identity check are in [Artifact audit](docs/ARTIFACT-AUDIT.md). The ready-to-paste GitHub release body is in [Release notes v1.0.0](docs/RELEASE-NOTES-v1.0.0.md). **No GitHub release, tag or publish has happened yet.**

## No backwards compatibility

**Bleek 1.0.0 is a clean re-release under a new name and identity and drops all support for previous `bleed` versions (0.1.x).** There is no upgrade path, no in-place upgrade, no migration of legacy settings or recovery keys, and no support for prior `bleed` releases; past commits remain in git history only. The following facts are **informational, not support or compatibility**:

- The installer's new AppId is `{23D82AF3-F962-431C-9266-22AC35F17256}`, so the 1.0.0 installer edition registers separately rather than upgrading an old `bleed` install. Removing the old edition is a manual, unsupported cleanup.
- Portable copies are standalone — replace or delete the old executable yourself; nothing is migrated.
- Recovery records live under `Software\Bleek\Recovery`, not `Software\Bleed\Recovery`. **1.0.0 never reads or migrates old `Software\Bleed\Recovery` records**; restore any still-quarantined folders from the Recycle Bin manually before emptying it.

## First run

Select an app and press **Enter** to open the Action menu, then choose **Uninstall**. The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, after the uninstaller exits, Bleek scans for leftovers. **All detected matches start selected, including possible matches.** Uncheck anything you want to keep, then choose **Delete selected (N)** beside **Close** — **checked leftovers are never deleted automatically**; no item is deleted without that confirmation after reviewing. Cleanup runs without individual prompts once confirmed.

**Force Removal** (`Shift+Del`) skips the publisher uninstaller and acts on every selected app in the GUI multi-selection. Forced batch removal is also available from the CLI with `--force-batch` (`--yes` is required to execute) and from the installer's own uninstaller with **Force selected (N) (restart)** (checked items only; locked checked files scheduled for deletion on restart; **unchecked items are never deleted**, `Software\Bleek\Recovery` records preserved in every hive). It sends the quarantined folder to the Recycle Bin. Back up important data first. Bleek cannot undo a completed purge. Registry backups are separate from recycled files; services and tasks may need to be recreated.

## Verification

Reproduce the measurements from the candidate assets:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleek\bleek.exe", "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe", "$env:USERPROFILE\Desktop\bleek\bleek-setup-1.0.0.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleek\bleek.exe"
```

Final gate evidence: `blood check` ok; `blood lint` 0 errors / 0 warnings; `blood test` 279 passed / 0 failed / 0 refused; `build.ps1` ok; `ISCC` 0 warnings; verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys). A 50 ms timer gives the window time to repaint before synchronous cleanup.

**Honest limitations:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and confirmation) and the interactive installer/uninstall pass on a disposable VM have not been exercised. Static inspection does not establish compatibility on every Windows configuration. See [Release checklist](docs/RELEASE-CHECKLIST.md).

[MIT license](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Embedded Cinzel-Bold font license](assets/fonts/Cinzel-OFL.txt) · [Inter font license (shipped, not embedded)](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono font license (shipped, not embedded)](assets/fonts/IBMPlexMono-OFL.txt) (only Cinzel-Bold is embedded in the app)