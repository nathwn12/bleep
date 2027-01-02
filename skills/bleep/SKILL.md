---
name: bleep
description: Work on Bleep, the clean-room Windows uninstaller in Q:/PROJECTS/PERSONAL/public/bleep. Use for source edits, identity/version changes, rule-pack validation, builds, releases and tests involving Blood, native Win32 C/Inno Setup code or docs.
---

# Bleep repository workflow

## Layout

- `src/` Blood sources; UI modules in `src/ui/` (`ui.blood`, `ui_depth.blood`, `ui_main.blood`).
- `native/` Win32 C sources and headers; includes `../generated/identity.h` and `../generated/icon_embed.h`.
- `tests/` Blood test modules and opt-in destructive `native-fixture.ps1`.
- `scripts/` `build.ps1` and `sync-config.ps1`.
- `generated/` sync-owned identity and installer includes (no root header copies).
- `installer/bleep.iss`, `rules/`, `assets/`, `docs/`, `readme-kit/`.
- `build/` is ignored output; `Desktop\bleep\` receives release executables and setup.

## Change identity or version

1. Edit `bleep.conf` only.
2. Run `pwsh -File .\scripts\sync-config.ps1`; never hand-edit `generated/` or sync-owned fields in `package.blood`.
3. Update README hero with `node readme-kit/readme-kit.mjs sync .`, then lint.

## Verify changes

```powershell
blood check
blood lint
blood test
pwsh -File .\scripts\build.ps1
ISCC /DPayloadDir=..\build /O"$env:USERPROFILE\Desktop\bleep" installer\bleep.iss
node readme-kit/readme-kit.mjs lint .
```

- Blood test discovery runs `*_tests.blood` under `tests/` and inline tests.
- `build.ps1` writes `build\bleep.exe` / `build\bleep-cli.exe` and copies them to `Desktop\bleep\`.
- `ISCC` payload path is relative to `installer/`, so `..\build` means repo `build\`.
- Do not run `tests/native-fixture.ps1` unless destructive HKCU/temp fixture tests are authorized.

## Safety invariants

- No automatic deletion or confirmation bypass; unchecked installer items are never deleted.
- Rule packs: six-field schema, protected roots, no wildcards/traversal/unknown env tokens/relative paths; app-specific HKCU/HKLM/HKCR keys only (system/Microsoft/Classes/CLSID/Uninstall/RegisteredApplications/Run/RunOnce and `Software\Bleep` rejected).
- Recovery records live under `Software\Bleep\Recovery`; preserve undo/purge paths. Never read or migrate `Software\Bleed\Recovery`.
- Binaries and installer are unsigned (`NotSigned`); never claim code signing or interactive GUI/installer VM verification unless actually performed.
- `docs/screenshot.png` is a deterministic public-icon fixture; keep it free of owner data.

## Release state

- [Download Bleep 0.1.1](https://github.com/nathwn12/bleep/releases/tag/v0.1.1). Published January 2, 2027. All uploaded SHA-256 digests match the tested builds.
- Only the owner authorizes commit, push, tag, release or publication. After a deliberate rebuild, re-measure sizes and hashes and update the release docs; never paste old or guessed hashes.
