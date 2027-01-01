# Bleed 0.1.1 release checklist

## Verify the candidate

Run these read-only checks from the directory containing the proposed GitHub asset:

```powershell
Get-FileHash .\bleed.exe -Algorithm SHA256
(Get-Item .\bleed.exe) | Select-Object Length, VersionInfo
(Get-AuthenticodeSignature .\bleed.exe).Status
llvm-readobj --file-headers --coff-imports --coff-resources .\bleed.exe
```

- [x] Compare the digest, size, signature and PE details with the [artifact audit](ARTIFACT-AUDIT.md). (SHA-256 `84BA79BCDE9CF66A4D5882C590B91ED8377EAED19E47DEC7EED5D63BB5DB1B63`, 3,241,984 bytes, `NotSigned`, AMD64 Windows GUI, 12 resources, 32 import DLLs.)
- [x] Windows file and product versions both report 0.1.1.0. (Verified on the final artifact; stamped from `theme.blood`.)
- [x] Source checks and tests passed for this revision (`blood check` ok, `blood test` 246 passed (cold run), `build.ps1` ok). Re-run `build.ps1` and repeat the audit if the executable changes.

## Test removal with a disposable app

- [x] Built a disposable per-user NSIS fixture (installs in ~1 s, no elevation) creating 11 tracked artifacts plus sentinel neighbors; recorded the [baseline](10WH.md) before removal.
- [x] Ran standard CLI removal (`--batch --yes`): the vendor uninstaller removed every artifact; sentinels survived.
- [x] Ran Force Removal (`--force-batch --yes`): traced=11 cleaned=11, recovery key saved, shortcuts and data folder recycled, sentinels survived. Busy state, duplicate-click guard and selection counts are covered by offscreen tests.
- [ ] GUI review flow (preselect, deselect, **Delete selected** count, Undo/Retry) still needs an interactive pass; the Inno Setup fixture retest also remains open.

## Publish

- [ ] Repository is public and the release tag is `v0.1.1`. Attach the audited `bleed.exe` (SHA-256 `84BA79BCDE9CF66A4D5882C590B91ED8377EAED19E47DEC7EED5D63BB5DB1B63`) and put its SHA-256 in the release notes. (Not done in this private-main pass: no tag, publish or visibility change.)
- [x] Release notes state Windows 10/11 x64 and English-only support, unsigned status, default selection, silent cleanup and recovery limits, plus untested scenarios.
- [ ] Download the release asset and compare its SHA-256 with the audit.
