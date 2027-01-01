# Bleek 1.0.0 release checklist

Identity, version, registry key, mutex, executable names, AppId and OS support are defined only in `bleek.conf`. `sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy and `generated/installer.inc.iss` and syncs `package.blood`; `build.ps1` calls `sync-config.ps1` first. Never hardcode those values in checks, generated code, build or installer scripts; release notes may quote the migration AppId and registry key. Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime): `bleek.conf` sets `min_os = "10.0.14393"`, the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition's native `osguard.c` guard requires build >= 14393 on AMD64 (refusing non-AMD64 with a clear message). `x64compatible` permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only.

Two editions are candidates:

- **Portable:** `Desktop\bleek\bleek.exe` (GUI) + `Desktop\bleek\bleek-cli.exe` (console), built by `pwsh -File .\build.ps1` and copied with forced overwrite into `Desktop\bleek\`.
- **Installer:** `Desktop\bleek\bleek-setup-1.0.0.exe`, built by `ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleek" installer\bleek.iss` (includes `generated/installer.inc.iss`).

## Verify the candidate

Run these read-only checks from the directory containing the proposed GitHub assets. Measured final SHA-256 digests and sizes are in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md) and [RELEASE.md](../RELEASE.md); do not invent values or carry over figures from earlier builds:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleek\bleek.exe", "$env:USERPROFILE\Desktop\bleek\bleek-cli.exe", "$env:USERPROFILE\Desktop\bleek\bleek-setup-1.0.0.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleek\bleek.exe"
```

Final measured hashes (all `NotSigned`):

| File | Bytes | SHA-256 | Authenticode |
| --- | ---: | --- | --- |
| `Desktop\bleek\bleek.exe` | 3,512,832 | `38EF5177EA99659292C8811BD739399F71FA5182FF85B1D90AB086BA9B25F62A` | `NotSigned` |
| `Desktop\bleek\bleek-cli.exe` | 3,512,832 | `5920EBB1F686D789874794A82E64D775A085B43C0F66FC16B4AE54B482EC2634` | `NotSigned` |
| `Desktop\bleek\bleek-setup-1.0.0.exe` | 3,476,676 | `2A33A924208A751C04913447A029FF1E3057CC96CBC00E66A2BD92F7B087A2EE` | `NotSigned` |

- [x] Compared each digest, size, signature and PE detail with the measured final build; recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md). Expect `NotSigned` on all editions; SmartScreen may warn.
- [x] Confirmed Windows file and product versions on `bleek.exe` and `bleek-cli.exe` match `bleek.conf` (stamped by `rcedit.exe` from `$($c.version).0`, `$c.display`, `$c.description`, `$c.gui_exe`, `$c.name`).
- [x] Confirmed the setup edition identity matches `generated/installer.inc.iss` (AppName, AppVersion, VersionInfoVersion, AppId, AppMutex, MinVersion, ArchitecturesAllowed, RegKey).
- [x] Final local gates passed for this revision: `blood check` ok, `blood lint` 0 errors / 0 warnings, `blood test` 279 passed / 0 failed / 0 refused, `build.ps1` ok, `ISCC` (Inno Setup 6.7.4) 0 warnings. Re-run and repeat the audit if any artifact changes.
- [x] Final `Desktop\bleek\` copies of `bleek.exe`, `bleek-cli.exe` and `bleek-setup-1.0.0.exe` measured with `Get-FileHash`; sizes, SHA-256 digests, PE architecture/subsystem, VersionInfo and `NotSigned` status recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md).
- [x] Verification harness `VERIFY-BLEEK PASS passed=55 failed=0`, including a disposable forced-batch + leftover-scan fixture (`traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys).

## Test removal with a disposable app

- [x] Built a disposable per-user fixture creating tracked artifacts plus sentinel neighbors; recorded the [baseline](10WH.md) before removal.
- [x] Ran standard CLI removal (`--batch --yes`): artifacts removed; sentinels survived.
- [x] Ran Force Removal (`--force-batch --yes`): forced batch + leftover-scan fixture `traced=6 cleaned=6`, sentinels survived, no lingering Recovery keys. Busy state, duplicate-click guard and selection counts are covered by offscreen tests.
- [ ] **GUI interactive pass:** optional in-depth leftover scan setting (default on, can be disabled), preselect, deselect, **Delete selected (N)** confirmation (checked leftovers never auto-deleted), multi-select Force Removal, Undo/Retry, menus, panels and DPI scaling.
- [ ] **Installer uninstall-time pass:** manual install/uninstall on a disposable Windows VM — optional in-depth leftover scan (skippable), conservative `{app}` preselection (only the two installed executables checked; unchecked items never deleted), `HKLM` plus every loaded `HKEY_USERS` SID / per-user profile Desktop and Start Menu Programs shortcut scan, checked-only deletion confirmation via **Delete selected (N)**, **Force selected (N) (restart)** with forced locked checked-file scheduling on restart, `Software\Bleek\Recovery` subtree protection in every hive. Scope limits: currently loaded user hives and profile roots only; offline profiles and redirected OneDrive-known-folder locations are not resolved separately.
- [ ] Inno Setup fixture retest remains open.

## Publish

- [ ] GitHub repository rename `nathwn12/bleed` → `nathwn12/bleek` (awaiting owner approval).
- [ ] Create and push tag `v1.0.0` (awaiting owner approval).
- [ ] Publish GitHub release `v1.0.0` with [docs/RELEASE-NOTES-v1.0.0.md](../docs/RELEASE-NOTES-v1.0.0.md) and attach the audited `Desktop\bleek\bleek.exe`, `Desktop\bleek\bleek-cli.exe` and `Desktop\bleek\bleek-setup-1.0.0.exe` with their measured SHA-256 digests (awaiting owner approval).
- [ ] Download each published release asset and compare its SHA-256 with the recorded audit (awaiting owner approval — no release exists yet).
- [x] Release notes state Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime), English-only support, both editions, unsigned status, optional in-depth leftover scan (default on, can be disabled), user-confirmed deletion of checked leftovers via **Delete selected (N)**, forced batch removal (GUI multi-select, installer **Force selected (N) (restart)** for checked items only with unchecked items never deleted, CLI `--force-batch` with `--yes`), migration caveats, recovery limits and untested scenarios.