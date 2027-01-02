# Changelog

## 0.1.1 · 2027-01-02 (local release candidate; not yet published)

Version bump to **Bleep 0.1.1** (Windows file version 0.1.1.0) for **Windows 10 1607 (build 14393)+ or Windows 11 x64**. All three local assets are unsigned (`NotSigned`); measured sizes, SHA-256 digests, PE details and VersionInfo are in [Artifact audit](docs/ARTIFACT-AUDIT.md), [RELEASE.md](RELEASE.md) and [Release notes v0.1.1](docs/RELEASE-NOTES-v0.1.1.md). `v0.1.0` remains the latest published release.

- **Root cleanup and dependency/build/CI/docs updates:** Blood sources moved to `src/` with UI modules under `src/ui/`; native C sources/headers moved to `native/`; Blood tests moved to `tests/`; build/identity scripts moved to `scripts/`. `package.blood` C source paths, `scripts/build.ps1` (outputs ignored `build\`, then copies to `Desktop\bleep\`), installer payload invocation (`/DPayloadDir=..\build`), tests, docs, README, AGENTS and CI were updated. Added `skills/bleep/SKILL.md`.
- **Single generated identity location:** `scripts/sync-config.ps1` generates only `generated/identity.h` and `generated/icon_embed.h` (root duplicate copies removed), computes the generator-relative `#embed` icon path, validates numeric `version`/`min_os` and icon existence, and reads the repo root relative to the script. CI verifies sync determinism.
- **Bug fixes and regressions:**
  - CLI banner now uses the configured display name and version instead of the stale `B L E E K` wordmark (regression test added).
  - `safe_rule()` rejects wildcards, `..` traversal, unknown env tokens, relative/non-drive-absolute paths, UNC paths, non-allowed registry roots, protected roots and Microsoft/SYSTEM/Classes/CLSID/Uninstall/RegisteredApplications/Run/RunOnce registry trees plus Bleep's own key; `load_rules()` filtering regression tests added (282 tests total).
  - `--winget-uninstall` id validation restricted to documented ASCII letters, digits, `.`, `-`, `_` in both Blood and native code; metacharacter regression cases added.
  - Installer uninstaller removes checked files/shortcuts/registry entries before checked directories (deepest-first, only when empty), schedules locked force-selected files while writable and restores attributes only if skip/fail, and checks recovery-path protection case-insensitively.
  - Estimated-size caveat uses singular `1 app reports no size` when one app lacks a size.

## 0.1.0 · Bleep

Rebranded from the earlier 0.1.x line to **Bleep 0.1.0** for **Windows 10 1607 (build 14393)+ or Windows 11 x64**. All three final artifacts are unsigned (`NotSigned`); measured SHA-256 digests, byte sizes, PE details and VersionInfo are in [Artifact audit](docs/ARTIFACT-AUDIT.md) and [RELEASE.md](RELEASE.md); the published GitHub release body is [Release notes v0.1.0](docs/RELEASE-NOTES-v0.1.0.md).

- **No backwards compatibility:** 0.1.0 is a clean re-release under the new name and identity. All support for previous `bleed` 0.1.x versions is dropped — no upgrade path, no in-place upgrade, no migration of legacy settings or recovery keys, and no compatibility with prior releases. Past commits remain in git history only; the new AppId and `Software\Bleep\Recovery` key are informational facts about 0.1.0's own identity, not migration support.

- **Rebrand and single identity source:** `bleep.conf` defines name, display name, version, publisher, description, AppId (`{23D82AF3-F962-431C-9266-22AC35F17256}`), registry key (`Software\Bleep`), mutex, GUI/CLI executable names, icon and OS/architecture support. `scripts/sync-config.ps1` generates `generated/identity.blood`, `generated/identity.h`, a root `identity.h` copy (historical 0.1.0 layout; removed in 0.1.1) and `generated/installer.inc.iss` and syncs `package.blood`; `scripts/build.ps1` invokes `scripts/sync-config.ps1` first. Product identity, version, registry path and executable names come from `bleep.conf`; internal recovery value names and cleanup tags retain a stable `Bleep` prefix for compatibility.
- **New icon:** Bleep icon set (`assets/bleep.ico`, `assets/bleep-512.png`, `assets/bleep.svg`) replaces the earlier branding, embedded in the portable PE resources and the installer.
- **Windows 10 1607 (build 14393)+ runtime guard:** `bleep.conf` sets `min_os = "10.0.14393"`; the native `native/osguard.c` guard requires an AMD64 process on build >= 14393 for the portable edition and refuses non-AMD64 with a clear message; the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible` (that setting permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only).
- **Installer edition:** `bleep-setup.exe` built from `installer/bleep.iss` (including `generated/installer.inc.iss`) with Inno Setup 6.7.4, installing both executables. Its uninstaller offers an optional in-depth leftover scan (skippable): only the two installed executables in `{app}` start checked, while other files/directories (possible user data) and uncertain registry subkeys start unchecked and **unchecked items are never deleted**, including in forced mode. The scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleep.exe`; `Software\Bleep\Recovery` is protected in every hive. Only currently loaded user hives and profile roots are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately. Checked leftovers are never deleted automatically — deletion requires explicit **Delete selected (N)** confirmation; **Force selected (N) (restart)** schedules locked checked files for deletion on restart after its own confirmation, and original file attributes are restored if deletion is skipped or fails. Because the AppId is new, the installer edition registers separately from the previous `bleed` edition; old records under `Software\Bleed\Recovery` are not auto-migrated.
- **Optional auto-depth-scan + mandatory confirmation:** GUI setting for the post-removal in-depth leftover scan, on by default and can be disabled. All detected matches start selected, including possible-tier matches (visually marked); **checked leftovers are never deleted automatically** and require **Delete selected (N)** after review.
- **Forced batch removal:** GUI multi-select **Force Removal** (`Shift+Del`) acts on every selected program; CLI `--force-batch` checks force quarantine eligibility for an exact-name batch and requires `--yes` to execute; the installer's uninstaller offers **Force selected (N) (restart)** (checked items only; unchecked items are never deleted).
- **Headless documentation capture:** `--screenshot-dir <dir>` writes `docs/screenshot.png` from an 18-entry deterministic everyday public-app fixture (Discord, Spotify, Steam, Brave, Visual Studio Code, etc.) with fixed neutral versions, sizes and dates, rendered in a hidden window with no visible window or focus steal, no host paths or owner-specific data, and no removal, scan or trace; it does not count as owner-driven GUI verification.
- **Verification:** `blood check` ok; `blood lint` 0 errors / 0 warnings; `blood test` 279 passed / 0 failed / 0 refused; `scripts/build.ps1` ok; `ISCC` 0 warnings; readme-kit lint PASS. Unsigned; the interactive GUI review/delete pass and installer/uninstall interactive pass on a disposable VM remain untested. GitHub tag and release `v0.1.0` are published at https://github.com/nathwn12/bleep/releases/tag/v0.1.0 (2027-01-01).

## Historical 0.1.x entries (superseded)

These entries describe the earlier `bleed` 0.1.x commits kept in git history only; 0.1.0 provides no compatibility, upgrade path, or support for them.

W2 CLI round:

- `--portable PATH`: recycle an explicit portable-app folder after dry-run preview (protected/shared folders and folders without a top-level executable are refused).
- `--winget-uninstall ID`: exact-id uninstall through the absolute System32 `winget.exe`, with list/command preview.
- `--undo GUID`: restore a quarantined folder by recovery tag across sessions; services and scheduled tasks are not restored.
- `--batch --silent`: prefer each app's `QuietUninstallString`, falling back to the Inno/NSIS heuristic only; the preview labels silent vs interactive per app.
- Standard batch re-scans each target after removal and reports error-tier and possible-tier leftovers; possible-tier items are never auto-deleted.
- Store removal poll is bounded at about 120 s with split results (`1` removed, `2` still running, `-3` not found).
- Portable, winget, and undo mutations append JSONL audit lines to the local application data log directory.

Main-window UI round (2026-12-28):

- The results list draws a visible scrollbar (proportional thumb at the right edge, drag to scroll; wheel scrolling unchanged).
- Entries without a registry size now fill in from bounded install-folder sums on a background tick, and the footer reports the total size once sizing completes, naming any sizes still unknown. Nothing is cached between launches.
- A lean search box in the footer shows the live type-to-find query with a clear button; typing anywhere still filters as you type, and Escape clears.

Bug-hunter fix round (2026-12-28):

- Cleanup manifests no longer accumulate: reused manifests are wiped at create, the shared `bleep-clean` tag root is deleted on full success, and chunked cleans use per-chunk manifest tags so later chunks cannot clobber earlier backups.
- The product's own recovery artifacts are filtered from trace reports at every layer (native report, GUI state, batch filter) instead of being attributed to the cleaned app.
- Generic name tokens (`core`, `edge`, `node`, `rust`) no longer claim foreign services/tasks by substring; shared/suite install folders are not claimed at Verified/conf-2 on scan/trace paths.
- Force-removal ownership: a DisplayIcon file or arbitrary uninstaller exe under a folder no longer proves ownership alone (stem/uninstaller-shape evidence required).
- Vendor uninstall tracking: stub exits no longer declare false end states (grace + registration quiescence), dialog close no longer discards a running vendor handle, and a second vendor cannot spawn while one is tracked running.
- Chunked cleans ignore selection toggles while deleting; a stale trace cache key no longer makes reopened dialogs report "nothing detected".
- Bogus purge-tag refusal dropped from ~15 s to ~1.5 s (no service/process enumeration in orphan-root collection).

### 0.1.1 · 2026-12-29 (superseded, git-history only; no GitHub tag)

- Version bump to 0.1.1 (Windows file version 0.1.1.0), single-sourced from `src/theme.blood` at the time.
- Folder-size batch now retries a transiently failed measure on a later sweep (up to three attempts) instead of settling as unknown forever; regression test added (246 tests).

### 0.1.0 · 2026-12-28 (superseded, pre-rebrand; git-history only; v0.1.0 tag reused for the 2027-01-01 Bleep release)

First public release for Windows 10 and 11 x64; identity was hardcoded in `src/theme.blood`, `package.blood` and C sources before the `bleep.conf` migration.

- Find desktop and Store apps by typing in the inventory. Use the Action menu, right-click or keyboard shortcuts to start removal.
- Review grouped leftovers with one selection count. Files appear beneath their folders.
- Force Removal can clean findings and recycle the installation folder automatically. Review the [recovery limits](README.md#safety-and-recovery) before use.
- Command-line removal: `bleep.exe --batch "App Name" --yes` runs the vendor uninstaller; add `--force-batch` for Force Removal without the window.
- Leftover tracing also probes install-folder stem names (no-space variants) for data folders and application registry keys.
- Built with Blood 0.0.25; `blood lint` reports no warnings.

Verified at the time with `blood check`, `blood lint`, `blood test` and `pwsh -File .\scripts/build.ps1`. End-to-end CLI removal was exercised against a disposable test app — see [Measurements](docs/10WH.md) and the [release notes](RELEASE.md).
