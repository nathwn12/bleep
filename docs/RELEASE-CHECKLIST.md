# Bleep 0.1.1 release checklist (local candidate)

> **Status:** local release candidate verified. Commit, push, tag and GitHub release are **not done** — they require owner authorization.

Identity, version, registry key, mutex, executable names, AppId and OS support are defined only in `bleep.conf`. `scripts/sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h` and `generated/installer.inc.iss` and syncs `package.blood`; `scripts/build.ps1` calls sync first. Never hardcode those values in checks, generated code, build or installer scripts; release notes may quote the migration AppId and registry key. Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime): `bleep.conf` sets `min_os = "10.0.14393"`, the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition's native `native/osguard.c` guard requires build >= 14393 on AMD64 (refusing non-AMD64 with a clear message). `x64compatible` permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only.

Two editions are built locally:

- **Portable:** `Desktop\bleep\bleep.exe` (GUI) + `Desktop\bleep\bleep-cli.exe` (console), built by `pwsh -File .\scripts\build.ps1` into ignored `build\` and copied with forced overwrite into `Desktop\bleep\`.
- **Installer:** `Desktop\bleep\bleep-setup.exe`, built by `ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` (includes `generated/installer.inc.iss`).

## Verify the candidate

Run these read-only checks from the repository. Measured final SHA-256 digests and sizes are in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md) and [RELEASE.md](../RELEASE.md); do not invent values or carry over figures from earlier builds:

```powershell
$assets = @("$env:USERPROFILE\Desktop\bleep\bleep.exe", "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe", "$env:USERPROFILE\Desktop\bleep\bleep-setup.exe")
Get-FileHash $assets -Algorithm SHA256
Get-Item $assets | Select-Object Name, Length, VersionInfo
Get-AuthenticodeSignature $assets | Select-Object Path, Status
llvm-readobj --file-headers --coff-imports --coff-resources "$env:USERPROFILE\Desktop\bleep\bleep.exe"
```

Measured local candidate hashes (all `NotSigned`):

| File | Bytes | SHA-256 | Authenticode |
| --- | ---: | --- | --- |
| `Desktop\bleep\bleep.exe` | 3,517,952 | `9CC7B301682E4B3E2A7FA5409B00341A4FD9882F681551129A2637E543AFDAAE` | `NotSigned` |
| `Desktop\bleep\bleep-cli.exe` | 3,517,952 | `5D7EF90FDD9F09A2194721C8A7D549EA7B8823077B8A024A280EEF013CC6056E` | `NotSigned` |
| `Desktop\bleep\bleep-setup.exe` | 3,478,876 | `4D0D69C94F53548752FE26A6335EA07AD0A2CE601A0980B1989CA7FCC898C163` | `NotSigned` |

- [x] Compared each digest, size, signature and PE detail with the measured 0.1.1 candidate; recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md). Expect `NotSigned` on all editions; SmartScreen may warn.
- [x] Confirmed Windows file and product versions on `bleep.exe` and `bleep-cli.exe` match `bleep.conf` (stamped by `rcedit.exe` from `$($c.version).0`, `$c.display`, `$c.description`, `$c.gui_exe`, `$c.name`).
- [x] Confirmed the setup edition identity matches `generated/installer.inc.iss` (AppName, AppVersion, VersionInfoVersion, AppId, AppMutex, MinVersion, ArchitecturesAllowed, RegKey).
- [x] Final local gates passed for this revision: `blood check` ok, `blood lint` 0 errors / 0 warnings, `blood test` 282 passed / 0 failed / 0 refused, `scripts/build.ps1` ok, `ISCC` (Inno Setup 6.7.4) successful compile, README gate PASS, `scripts/sync-config.ps1` deterministic. Re-run and repeat the audit if any artifact changes.
- [x] Final `Desktop\bleep\` copies of `bleep.exe`, `bleep-cli.exe` and `bleep-setup.exe` measured with `Get-FileHash`; sizes, SHA-256 digests, PE architecture/subsystem, VersionInfo and `NotSigned` status recorded in [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md).
- [x] Local release-asset copies staged outside the repo for owner review (same three hashes).

## Test removal with a disposable app

- [x] Historical baseline: disposable per-user fixture tracked artifacts plus sentinel neighbors; recorded in [10WH.md](10WH.md). Not re-run for 0.1.1 (no destructive host tests were run for this candidate).
- [ ] **GUI interactive pass:** optional in-depth leftover scan setting (default on, can be disabled), preselect, deselect, **Delete selected (N)** confirmation (checked leftovers never auto-deleted), multi-select Force Removal, Undo/Retry, menus, panels and DPI scaling.
- [ ] **Installer uninstall-time pass:** manual install/uninstall on a disposable Windows VM - optional in-depth leftover scan (skippable), conservative `{app}` preselection (only the two installed executables checked; unchecked items never deleted), `HKLM` plus every loaded `HKEY_USERS` SID / per-user profile Desktop and Start Menu Programs shortcut scan, checked-only deletion confirmation via **Delete selected (N)**, checked directory cleanup after children, **Force selected (N) (restart)** with forced locked checked-file scheduling on restart, `Software\Bleep\Recovery` subtree protection in every hive.
- [ ] Inno Setup fixture retest remains open.

## Publish (owner-only; not done for this candidate)

- [ ] Commit the cleanup/bug-fix/0.1.1 candidate changes (one concern per commit, normalize CRLF/LF and verify no `.pre-edit.bak` residue).
- [ ] Push the branch to `nathwn12/bleep` and wait for CI `.github/workflows/readme-gate.yml` to pass.
- [ ] Create and push tag `v0.1.1`.
- [ ] Publish GitHub release `v0.1.1` with [docs/RELEASE-NOTES-v0.1.1.md](../docs/RELEASE-NOTES-v0.1.1.md) and attach `bleep.exe`, `bleep-cli.exe`, `bleep-setup.exe` (measured hashes above).
- [ ] Compare each uploaded release asset SHA-256 with [ARTIFACT-AUDIT.md](ARTIFACT-AUDIT.md).
- [ ] After publication, amend the candidate-status wording in README/RELEASE/CHANGELOG/AGENTS/this checklist with the published URL and date; keep v0.1.0 notes historical.
