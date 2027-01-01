# Bleek 1.0.0

For **Windows 10/11 x64 only**. The installer enforces `MinVersion=10.0` and `ArchitecturesAllowed=x64compatible`; the portable edition enforces Windows 10+ x64 at runtime via the native `osguard.c` guard. The interface is English-only and both editions are **unsigned (`NotSigned`)** — SmartScreen may warn.

Two editions ship from the same code, with all product identity and version taken solely from `bleek.conf` via `sync-config.ps1` (generated `identity.blood`, `identity.h`, a root `identity.h` copy and `installer.inc.iss`; no hardcoded brand, version, AppId, registry key or path):

- **Portable:** `bleek.exe` (AMD64 Windows GUI) and `bleek-cli.exe` (AMD64 Windows CUI) — run directly, no installation, scheduled task or startup entry.
- **Installer:** `bleek-setup-1.0.0.exe` — built with Inno Setup 6.7.4 from `installer/bleek.iss` (which includes `generated/installer.inc.iss`), installs both executables and offers an optional desktop shortcut. Its uninstaller offers an **optional in-depth leftover scan** (skippable), explicit **Delete selected (N)** confirmation before any checked leftover is removed, **Force remove all** with locked-file deletion scheduled on restart, and protection of `Software\Bleek\Recovery` records.

## Measured final artifacts

| File | Bytes | SHA-256 | Authenticode |
| --- | ---: | --- | --- |
| `bleek.exe` | 3,418,624 | `48CF92F7DCD9CAA602E1E69BA25BCB946EFACEB433053490A27EA2E995F69E5F` | `NotSigned` |
| `bleek-cli.exe` | 3,418,624 | `017ECB7AC393F54BB2A65B43777D6685DCBFD1D1119C771CD4C351005250A514` | `NotSigned` |
| `bleek-setup-1.0.0.exe` | 3,409,218 | `DC15579242B383E6AD4F42D2937FB2D94FCB4130F6CDCF69600698EDDB58D9CA` | `NotSigned` |

VersionInfo, PE details and the config-driven identity check are in [Artifact audit](docs/ARTIFACT-AUDIT.md). The ready-to-paste GitHub release body is in [Release notes v1.0.0](docs/RELEASE-NOTES-v1.0.0.md). **No GitHub release, tag or publish has happened yet.**

## Migration from `bleed`

The repository is moving from `nathwn12/bleed` to `nathwn12/bleek`. The installer's new AppId is `{23D82AF3-F962-431C-9266-22AC35F17256}`, so the 1.0.0 installer edition registers separately from the previous edition rather than upgrading it in place; uninstall the old edition yourself if you want it removed. Portable copies need no migration — replace or delete the old executable. Recovery records now live under `Software\Bleek\Recovery` instead of `Software\Bleed\Recovery`; **old records under `Software\Bleed\Recovery` are not auto-migrated**, so restore any still-quarantined folders from the Recycle Bin manually before emptying it.

## First run

Select an app and press **Enter** to start its uninstaller. The post-removal **in-depth leftover scan is optional** — a GUI setting that is on by default and can be disabled. When enabled, after the uninstaller exits, Bleek scans for leftovers. **All detected matches start selected, including possible matches.** Uncheck anything you want to keep, then choose **Delete selected (N)** beside **Close** — **checked leftovers are never deleted automatically**; no item is deleted without that confirmation after reviewing. Cleanup runs without individual prompts once confirmed.

**Force Removal** (`Shift+Del`) skips the publisher uninstaller and acts on every selected app in the GUI multi-selection. Forced batch removal is also available from the CLI with `--force-batch` (`--yes` is required to execute) and from the installer's own uninstaller with **Force remove all** (locked files scheduled for deletion on restart, `Software\Bleek\Recovery` records preserved). It sends the quarantined folder to the Recycle Bin. Back up important data first. Bleek cannot undo a completed purge. Registry backups are separate from recycled files; services and tasks may need to be recreated.

## Verification

Reproduce the measurements from the candidate assets:

```powershell
$assets = @('.\bleek.exe', '.\bleek-cli.exe', '.\bleek-setup-1.0.0.exe')
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources .\bleek.exe
```

Final gate evidence: `blood check` ok; `blood lint` 0 errors / 0 warnings; `blood test` 268 passed / 0 failed / 0 refused; `build.ps1` ok; `ISCC` 0 warnings; verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys). A 50 ms timer gives the window time to repaint before synchronous cleanup.

**Honest limitations:** the interactive GUI review/delete pass (menus, panels, DPI scaling, deselect and confirmation) and the interactive installer/uninstall pass on a disposable VM have not been exercised. Static inspection does not establish compatibility on every Windows configuration. See [Release checklist](docs/RELEASE-CHECKLIST.md).

[MIT license](LICENSE) · [Blood license](BLOOD-LICENSE.txt) · [Cinzel license](assets/fonts/Cinzel-OFL.txt) · [Inter license](assets/fonts/Inter-OFL.txt) · [IBM Plex Mono license](assets/fonts/IBMPlexMono-OFL.txt)