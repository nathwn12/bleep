# Bleek 1.0.0 release checklist

Identity, version, registry key, mutex, executable names, AppId and OS support are defined only in `bleek.conf`. `sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss` and syncs `package.blood`; `build.ps1` calls `sync-config.ps1` first. Never hardcode those values in checks or release notes. Windows 10/11 x64 only: the installer enforces `MinVersion=10.0` and x64; the portable edition enforces Windows 10+ x64 at runtime via `osguard.c`.

Two editions are candidates:

- **Portable:** `bleek.exe` (GUI) + `bleek-cli.exe` (console), built by `pwsh -File .\build.ps1`.
- **Installer:** `bleek-setup-1.0.0.exe`, built by `ISCC /DPayloadDir=.. installer\bleek.iss` (includes `generated/installer.inc.iss`).

## Verify the candidate

Run these read-only checks from the directory containing the proposed GitHub assets. Measured final SHA-256 digests and sizes are in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md) and [RELEASE.md](../RELEASE.md); do not invent values or carry over figures from earlier builds:

```powershell
$assets = @('.\bleek.exe', '.\bleek-cli.exe', '.\bleek-setup-1.0.0.exe')
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources .\bleek.exe
```

- [x] Compared each digest, size, signature and PE detail with the measured final build; recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md). Expect `NotSigned` on all editions; SmartScreen may warn.
- [x] Confirmed Windows file and product versions on `bleek.exe` and `bleek-cli.exe` match `bleek.conf` (stamped by `rcedit.exe` from `$($c.version).0`, `$c.display`, `$c.description`, `$c.gui_exe`, `$c.name`).
- [x] Confirmed the setup edition identity matches `generated/installer.inc.iss` (AppName, AppVersion, VersionInfoVersion, AppId, AppMutex, MinVersion, ArchitecturesAllowed, RegKey).
- [x] Final local gates passed for this revision: `blood check` ok, `blood lint` 0 errors / 0 warnings, `blood test` 268 passed / 0 failed / 0 refused, `build.ps1` ok, `ISCC` (Inno Setup 6.7.4) 0 warnings. Re-run and repeat the audit if any artifact changes.
- [x] Final desktop copies of `bleek.exe`, `bleek-cli.exe` and `bleek-setup-1.0.0.exe` measured with `Get-FileHash`; sizes, SHA-256 digests, PE architecture/subsystem, VersionInfo and `NotSigned` status recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md).
- [x] Verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys).

## Test removal with a disposable app

- [x] Built a disposable per-user fixture creating tracked artifacts plus sentinel neighbors; recorded the [baseline](10WH.md) before removal.
- [x] Ran standard CLI removal (`--batch --yes`): artifacts removed; sentinels survived.
- [x] Ran Force Removal (`--force-batch --yes`): forced batch + leftover-scan fixture `traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys. Busy state, duplicate-click guard and selection counts are covered by offscreen tests.
- [ ] **GUI interactive pass:** optional in-depth leftover scan setting (default on, can be disabled), preselect, deselect, **Delete selected (N)** confirmation (checked leftovers never auto-deleted), multi-select Force Removal, Undo/Retry, menus, panels and DPI scaling.
- [ ] **Installer uninstall-time pass:** manual install/uninstall on a disposable Windows VM — optional in-depth leftover scan (skippable), checked-only deletion confirmation via **Delete selected (N)**, **Force remove all** with forced locked-file scheduling on restart, `Software\Bleek\Recovery` subtree protection.
- [ ] Inno Setup fixture retest remains open.

## Publish

- [ ] GitHub repository rename `nathwn12/bleed` → `nathwn12/bleek` (awaiting owner approval).
- [ ] Create and push tag `v1.0.0` (awaiting owner approval).
- [ ] Publish GitHub release `v1.0.0` with [docs/RELEASE-NOTES-v1.0.0.md](../docs/RELEASE-NOTES-v1.0.0.md) and attach the audited `bleek.exe`, `bleek-cli.exe` and `bleek-setup-1.0.0.exe` with their measured SHA-256 digests (awaiting owner approval).
- [ ] Download each published release asset and compare its SHA-256 with the recorded audit (awaiting owner approval — no release exists yet).
- [x] Release notes state Windows 10/11 x64 only, English-only support, both editions, unsigned status, optional in-depth leftover scan (default on, can be disabled), user-confirmed deletion of checked leftovers via **Delete selected (N)**, forced batch removal (GUI multi-select, installer **Force remove all**, CLI `--force-batch` with `--yes`), migration caveats, recovery limits and untested scenarios.