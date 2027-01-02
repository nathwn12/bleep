# AGENTS.md — Bleep

Bleep is a clean-room Windows uninstaller for Windows 10 1607 (build 14393)+ / 11 x64, written in Blood. `v0.1.0` is the latest published release at `https://github.com/nathwn12/bleep/releases/tag/v0.1.0` (2027-01-01). `v0.1.1` is a locally verified release candidate with measured local assets; it has not been committed, tagged or published.

## Repository layout

- `src/` — Blood sources (`main.blood`, `types.blood`, `rules.blood`, `scan.blood`, `batch.blood`, `report.blood`, `theme.blood`, `win32.blood`, `app_icons.blood`, `native_chrome.blood`); UI modules in `src/ui/` (`ui.blood`, `ui_depth.blood`, `ui_main.blood`).
- `native/` — Win32 C sources and headers (`cleanup.c`, `trace.c`, `caption.c`, `store.c`, `capture.c`, `osguard.c`, `owned.c`, `close.c`, `restore.c`, `pending.c`, `fixture_icons.c`, `menus.h`, `panels.h`).
- `tests/` — Blood test modules (`docs_tests.blood`, `scan_tests.blood`, `win32_tests.blood`) and the opt-in destructive `native-fixture.ps1`.
- `scripts/` — `build.ps1` and `sync-config.ps1`.
- `generated/` — sync-owned `identity.blood`, `identity.h`, `icon_embed.h`, `installer.inc.iss`.
- `installer/bleep.iss`, `rules/`, `assets/`, `docs/`, `readme-kit/`, `skills/bleep/SKILL.md`.
- `build/` is ignored local build output; release copies go to `Desktop\bleep\`.

## Single source of truth

- `bleep.conf` owns identity: name, display, version, publisher, description, support, AppId, registry key, mutex, GUI/CLI executable names, icon, and OS/architecture.
- Run `pwsh -File .\scripts\sync-config.ps1` after editing `bleep.conf`; it generates `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h` and `generated/installer.inc.iss`, validates numeric version/min_os and icon existence, and syncs version/icon/product/description fields in `package.blood`. There are no root header copies; native sources include `../generated/identity.h` and `../generated/icon_embed.h` directly. Generated files and those `package.blood` identity fields are sync-owned; do not hand-edit them. `scripts/build.ps1` calls sync first.
- `readme-kit/config.json` reads version from `bleep.conf`. Never hand-edit the hero between `<!-- readme-kit:begin hero -->` and `<!-- readme-kit:end hero -->`; regenerate with `node readme-kit/readme-kit.mjs sync .` then `node readme-kit/readme-kit.mjs lint .`.
- Product identity is Bleep 0.1.1 (local candidate; v0.1.0 published). No backwards compatibility with `bleed` 0.1.x; never read or migrate `Software\Bleed\Recovery`. Internal recovery value names/tags retain a stable `Bleep` prefix for compatibility.

## Build and verification

- Toolchain: Blood 0.0.30 (UI deps pinned via `refs/tags/v0.0.30` in `package.lock`), PowerShell 7 (`pwsh`), LLVM (`llvm-objcopy`, `llvm-strip`), `rcedit.exe`, and Inno Setup 6 (`ISCC`, `installer/bleep.iss`).
- After code-adjacent edits run `blood check`, `blood lint`, `blood test`, `pwsh -File .\scripts\build.ps1`, the `ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` command (see README Build), and `node readme-kit/readme-kit.mjs lint .`. `scripts/build.ps1` writes `build\bleep.exe` / `build\bleep-cli.exe` and delivers both to `Desktop\bleep\`; `ISCC` builds `bleep-setup.exe` there from the `build\` payload.
- CI `.github/workflows/readme-gate.yml` enforces the readme-kit lint and checks that `scripts/sync-config.ps1` leaves tracked generated files unchanged. Keep it green.
- Measured artifact sizes and SHA-256 digests live in `RELEASE.md`, `docs/ARTIFACT-AUDIT.md`, `docs/RELEASE-NOTES-v0.1.1.md`, `docs/RELEASE-CHECKLIST.md`, and (historically) `docs/RELEASE-NOTES-v0.1.0.md`. Update them only after a deliberate rebuild and fresh measurement; never paste unverified hashes.

## Safety rules

- Bleep deletes leftovers only after user review: never auto-confirm destructive operations, never broaden `{app}` preselection, never touch sentinel or neighbor files.
- Rule packs follow `CONTRIBUTING.md`: protected roots, safe/moderate rules only, six-field schema, and `safe_rule()`. `safe_rule()` rejects wildcards, traversal, unknown env tokens, relative paths, protected path roots, and system/Microsoft/Classes/Uninstall/RegisteredApplications/Run keys; never broaden valid paths or keys.
- Recovery records live under `Software\Bleep\Recovery`; preserve them and the undo path.
- Both executables and the installer are unsigned (`NotSigned`); SmartScreen warnings are expected. Do not claim code signing.
- `docs/screenshot.png` is a deterministic fixture capture with public brand-style app icons and no owner apps, paths, or usernames. Keep it that way.
- Interactive GUI review/delete and installer/uninstall VM passes remain untested; do not claim them from the fixture screenshot or unit tests. Do not run `tests/native-fixture.ps1` destructively unless the owner explicitly asks.

## Editing discipline

- Diagnose read-only first; use BOM-proof atomic tools (such as blood-forge) for file edits when appropriate, and remove any `.pre-edit.bak` residue afterward.
- One concern per commit. When a doc says "pre-publication" or "awaiting owner" after a release is live, amend it with measured evidence.
- Report exact commands, hashes, and verification results. Never claim tests passed unless you ran them.
