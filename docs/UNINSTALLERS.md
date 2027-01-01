# Windows uninstall workflows

## Standard removal

Start with **Uninstall**. Bleed checks the registered command or MSI product and monitors registration after launch. For MSI, `MsiConfigureProductExW` uses `REBOOT=ReallySuppress`. A vendor uninstaller can still ask for input. If Windows reports that a restart is needed, restart manually and check the result again.

For a Store app, choose **View → Microsoft Store apps** and select the package there. Bleed calls WinRT and rechecks the full package name. [Store notes](APPX-NOTES.md) explain the limits of that check.

## Force removal and recovery

Use force removal for a broken desktop uninstaller only after checking the selected registration and installation folder.

1. **Check eligibility.** Bleed requires a dedicated folder and a leaf registration under HKCU or HKLM. Shared or protected locations, nested registration keys and entries marked `WindowsInstaller`, `SystemComponent` or `NoRemove` can block the operation.
2. **Resolve blockers.** Save work before closing apps. The normal close path requests window closure and can stop eligible services. **Force close** can terminate processes and delete matching services and scheduled tasks. These changes cannot be undone by restoring the folder.
3. **Review the footprint.** With the restore-point preference on, Bleed takes a Windows restore point (and stops if that fails). It then sends the folder to the Recycle Bin and deletes the registration. Review checked paths carefully. GUI finalization can clean checked items automatically.
4. **Check the result.** The folder is in the Recycle Bin (restore it there to recover the files; a restore point does not restore user data). If recycling is blocked, the force review may offer deletion at restart. Scheduling alone does not establish removal.

For a folder quarantined by an older Bleed build, use `bleed-cli.exe --purge-tag "{GUID}" --dry-run` with the actual recovery tag. Execution requires `--yes` and normally recycles the folder. Adding `--permanent` bypasses the Recycle Bin. This differs from `--purge NAME`, which opens force review.

## Batch review

Use exact display names separated by a quoted pipe, or `--batch-file PATH` with one name per line. Preview first:

```powershell
.\bleed-cli.exe --batch "Example Editor|Example Viewer" --dry-run
.\bleed-cli.exe --batch-file .\targets.txt --force-batch --dry-run
```

Unresolved targets or an empty selection stop execution. Review force eligibility separately. With `--yes` and without `--dry-run`, `--force-batch` actually force-recycles eligible apps and deletes their registrations. Read each result before retrying a partial batch.

## Leftovers

After deregistration, owned cleanup checks folders, shortcuts pointing into the install location and `App Paths` keys. The manifest it writes under `HKCU\Software\Bleed\Recovery\Owned-{GUID}` before acting is deleted when the operation ends; it cannot restore arbitrary deleted data. Review [rule findings](RULE-SCHEMA.md) independently of the uninstall result.
