# Bleed 0.1.1 artifact audit

The GitHub release targets Windows 10 and 11 x64. The portable application has an English interface.

Windows reports Bleed 0.1.1.0, matching the 0.1.1 [package](../package.blood) and interface.

| Property | Inspected value |
| --- | --- |
| File | `bleed.exe` |
| SHA-256 | `84BA79BCDE9CF66A4D5882C590B91ED8377EAED19E47DEC7EED5D63BB5DB1B63` |
| Size | 3,241,984 bytes |
| PE target | AMD64, Windows GUI |
| Authenticode | Unsigned (`NotSigned`); SmartScreen may warn |
| Resources | 12: nine icons, one icon group, version information and an application manifest |
| Direct imports | 32 DLLs and API sets, including Windows, WinRT and Universal CRT components |

The import table lists no third-party runtime. Static inspection does not establish compatibility on every supported Windows configuration.

## Removal and recovery

**All detected matches start selected; Possible matches are visually marked.** Review paths and clear anything you want to keep before choosing **Delete selected**. Cleanup proceeds without individual prompts.

Force Removal skips the publisher uninstaller: the restore-point preference is opt-in and off by default; with it on, Bleed takes a Windows restore point first (and stops if that fails), then sends the installation folder directly to the Recycle Bin and deletes the entry. The folder stays recoverable from the Recycle Bin until it is emptied. Permanent deletion bypasses the Recycle Bin. Restoring files alone cannot restore removed services, scheduled tasks or registry entries.

## Evidence limits

Pre-law build: open DESIGN-LAW violations remain — Law 5 (`OwnedCleanRun` cleans synchronously on the UI thread) and Law 9 residue (quarantine GUID recovery records persist between operations by design until purge; a process killed mid-operation can leave at most one pid-named temp per surface until the next launch sweep). Per-chunk manifest GUID tags and the ephemeral batch tag are deleted at operation end. There is no persistent cache; the only standing creation is the `view.ini` preference (see [Capabilities](CAPABILITIES.md)). Golden-state claims require zero open violations.

The recorded offscreen tests cover selection counts, the busy state and duplicate clicks. End-to-end CLI removal was verified against a disposable NSIS fixture app (standard and force); live GUI removal and the [Inno Setup retest](10WH.md) remain unverified. Coverage of `UFH\SHC` is unconfirmed. The review tree does not list individual registry values or show per-file sizes and dates.
