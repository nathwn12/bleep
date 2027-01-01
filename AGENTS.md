# AGENTS.md — Bleep

Bleep is a clean-room Windows uninstaller for Windows 10 1607 (build 14393)+ / 11 x64, written in Blood. Version 0.1.0 is published at `https://github.com/nathwn12/bleep/releases/tag/v0.1.0`.

## Single source of truth

- `bleep.conf` owns identity: name, display, version, publisher, description, support, AppId, registry key, mutex, GUI/CLI executable names, icon, and OS/architecture.
- Run `pwsh -File .\sync-config.ps1` after editing `bleep.conf`; it generates `generated/identity.blood`, `generated/identity.h`, root `identity.h`, `generated/icon_embed.h`, root `icon_embed.h` and `generated/installer.inc.iss`, and syncs version/icon/product/description fields in `package.blood`. Generated files and those `package.blood` identity fields are sync-owned; do not hand-edit them. `build.ps1` calls sync first.
- `readme-kit/config.json` reads version from `bleep.conf`. Never hand-edit the hero between `<!-- readme-kit:begin hero -->` and `<!-- readme-kit:end hero -->`; regenerate with `node readme-kit/readme-kit.mjs sync .` then `node readme-kit/readme-kit.mjs lint .`.
- Product identity is Bleep 0.1.0. No backwards compatibility with `bleed` 0.1.x; never read or migrate `Software\Bleed\Recovery`.

## Build and verification

- Toolchain: Blood 0.0.30 (UI deps pinned via `refs/tags/v0.0.30` in `package.lock`), PowerShell 7 (`pwsh`), LLVM (`llvm-objcopy`, `llvm-strip`), `rcedit.exe`, and Inno Setup 6 (`ISCC`, `installer/bleep.iss`).
- After code-adjacent edits run `blood check`, `blood lint`, `blood test`, `pwsh -File .\build.ps1`, the `ISCC /DPayloadDir=.. /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss` command (see README Build), and `node readme-kit/readme-kit.mjs lint .`. `build.ps1` delivers `bleep.exe` and `bleep-cli.exe` to `Desktop\bleep\`; `ISCC` builds `bleep-setup.exe` there.
- CI `.github/workflows/readme-gate.yml` enforces the readme-kit lint. Keep it green.
- Measured artifact names, sizes and SHA-256 digests live in `RELEASE.md`, `docs/ARTIFACT-AUDIT.md`, `docs/RELEASE-NOTES-v0.1.0.md`, `docs/RELEASE-CHECKLIST.md`, and the published release assets. Update them only after a deliberate rebuild and fresh measurement; never paste unverified hashes.

## Safety rules

- Bleep deletes leftovers only after user review: never auto-confirm destructive operations, never broaden `{app}` preselection, never touch sentinel or neighbor files.
- Rule packs follow `CONTRIBUTING.md`: protected roots, safe/moderate rules only, six-field schema, and `safe_rule()`; never broaden paths.
- Recovery records live under `Software\Bleep\Recovery`; preserve them and the undo path.
- Both executables and the installer are unsigned (`NotSigned`); SmartScreen warnings are expected. Do not claim code signing.
- `docs/screenshot.png` is a deterministic fixture capture with public brand-style app icons and no owner apps, paths, or usernames. Keep it that way.
- Interactive GUI review/delete and installer/uninstall VM passes remain untested; do not claim them from the fixture screenshot or unit tests.

## Editing discipline

- Diagnose read-only first; use BOM-proof atomic tools (such as blood-forge) for file edits when appropriate, and remove any `.pre-edit.bak` residue afterward.
- One concern per commit. When a doc says "pre-publication" or "awaiting owner" after a release is live, amend it with measured evidence.
- Report exact commands, hashes, and verification results. Never claim tests passed unless you ran them.
