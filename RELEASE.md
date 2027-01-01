# Bleed 0.1.1

For **Windows 10 and 11 x64**. Download `bleed.exe` and run it directly. The interface is in English. The executable is unsigned and SmartScreen may warn.

## First run

Select an app and press **Enter** to start its uninstaller. Review any remaining items by group. **All matches are preselected**, including possible matches. Uncheck anything you want to keep, then choose **Delete selected (N)** beside **Close**. Cleanup runs without individual prompts.

**Force Removal can act before review.** It can automatically clean findings and send the quarantined folder to the Recycle Bin. Back up important data first. Bleed cannot undo a completed purge. Registry backups are separate from recycled files; services and tasks may need to be recreated.

## Verification

```powershell
Get-FileHash .\bleed.exe -Algorithm SHA256
```

| Property | Value |
| --- | --- |
| SHA-256 | `84BA79BCDE9CF66A4D5882C590B91ED8377EAED19E47DEC7EED5D63BB5DB1B63` |
| Size | 3,241,984 bytes |
| Windows file version | 0.1.1.0 |
| Checks | `blood check` ok, `blood test` 246 passed (cold run), `build.ps1` ok; `blood lint` 0 warnings |

The delete button shows a busy state and ignores repeat clicks. A 50 ms timer gives the window time to repaint before synchronous cleanup. End-to-end CLI removal was verified with a disposable per-user test app (standard `--batch` and force `--force-batch`): all 11 fixture artifacts were removed, sentinel files survived, and a recovery key was saved — see [Measurements](docs/10WH.md). Live GUI interaction (menus, panels, DPI scaling) remains to be exercised interactively.

[Artifact audit](https://github.com/nathwn12/bleed/blob/v0.1.1/docs/ARTIFACT-AUDIT.md) · [Blood license](https://github.com/nathwn12/bleed/blob/v0.1.1/BLOOD-LICENSE.txt) · [Cinzel license](https://github.com/nathwn12/bleed/blob/v0.1.1/assets/fonts/Cinzel-OFL.txt) · [Inter license](https://github.com/nathwn12/bleed/blob/v0.1.1/assets/fonts/Inter-OFL.txt) · [IBM Plex Mono license](https://github.com/nathwn12/bleed/blob/v0.1.1/assets/fonts/IBMPlexMono-OFL.txt)
