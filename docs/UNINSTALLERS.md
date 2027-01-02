# Windows uninstall workflows

## Standard removal

Start with **Uninstall**. Bleep checks the registered command or MSI product and monitors registration after launch. For MSI, `MsiConfigureProductExW` uses `REBOOT=ReallySuppress`. A vendor uninstaller can still ask for input. If Windows reports that a restart is needed, restart manually and check the result again.

For a Store app, choose **View → Microsoft Store apps** and select the package there. Bleep calls WinRT and rechecks the full package name. [Store notes](APPX-NOTES.md) explain the limits of that check.

## Force removal and recovery

Use force removal for a broken desktop uninstaller only after checking the selected registration and installation folder.

1. **Check eligibility.** Bleep requires a dedicated folder and a leaf registration under HKCU or HKLM. Shared or protected locations, nested registration keys and entries marked `WindowsInstaller`, `SystemComponent` or `NoRemove` can block the operation.
2. **Resolve blockers.** Save work before closing apps. The normal close path requests window closure and can stop eligible services. **Force close** can terminate processes and delete matching services and scheduled tasks. These changes cannot be undone by restoring the folder.
3. **Review the footprint.** With the restore-point preference on, Bleep takes a Windows restore point (and stops if that fails). It then sends the folder to the Recycle Bin and deletes the registration. Review checked paths carefully; **checked leftovers are never deleted automatically** — the user confirms via **Delete selected (N)** after reviewing.
4. **Check the result.** The folder is in the Recycle Bin (restore it there to recover the files; a restore point does not restore user data). If recycling is blocked, the force review may offer deletion at restart. Scheduling alone does not establish removal.

For a folder quarantined by this 0.1.x build with a `Software\Bleep\Recovery` record, use `bleep-cli.exe --purge-tag "{GUID}" --dry-run` with the actual recovery tag. Execution requires `--yes` and normally recycles the folder. Adding `--permanent` bypasses the Recycle Bin. This differs from `--purge NAME`, which opens force review. Older `bleed` 0.1.x quarantines and `Software\Bleed\Recovery` records are historical-only: Bleep 0.1.x does not read or migrate them and offers no compatibility guarantee.

## Batch review

Use exact display names separated by a quoted pipe, or `--batch-file PATH` with one name per line. Preview first:

```powershell
& "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe" --batch "Example Editor|Example Viewer" --dry-run
& "$env:USERPROFILE\Desktop\bleep\bleep-cli.exe" --batch-file .\targets.txt --force-batch --dry-run
```

Unresolved targets or an empty selection stop execution. `--force-batch` checks force quarantine eligibility instead of launching standard uninstallers; review force eligibility separately. `--yes` is required to execute (`--dry-run` only previews). With `--yes` and without `--dry-run`, `--force-batch` actually force-recycles eligible apps and deletes their registrations. Read each result before retrying a partial batch.

## Installer edition uninstall

The installer edition's own uninstaller (Windows 10 1607 (build 14393)+ or Windows 11 x64, enforcing `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`; the native `native/osguard.c` runtime requires AMD64 and refuses non-AMD64 with a clear message, so the supported runtime is x64 only) offers an **optional in-depth leftover scan** (default on, skippable) of its own installation. **Unchecked items are never deleted**, including in forced mode; original file attributes are restored if deletion is skipped or fails. User hives and profiles are enumerated dynamically — no user name or SID is hardcoded (executable names and registry keys come from `bleep.conf` via `generated/installer.inc.iss`).

- **Conservative `{app}` preselection:** only the two installed executables (`bleep.exe` and `bleep-cli.exe`, from `GUI_EXE`/`CLI_EXE`) in `{app}` start checked. Every other file and directory under `{app}` (possible user configuration or documents) starts unchecked, as do registry subkeys that may hold state. Verified matches such as shortcuts pointing into `{app}`, direct product registry values and `Run` values pointing to `{app}\bleep.exe` start checked. If a user checks files or folders, files/shortcuts/registry entries are processed first and checked directories are removed deepest-first only when empty after their checked children. Review checked paths carefully.
- **Multi-user scan:** the scan covers `HKLM` plus every loaded user SID under `HKEY_USERS` (labeled `HKU\<SID> [username]`), per-user profile Desktop and Start Menu Programs shortcuts, and `Run` values pointing to `{app}\bleep.exe`; common Desktop, Start Menu and Startup roots are scanned as well. `Software\Bleep\Recovery` is protected in every hive.
- **Explicit confirmation:** **checked leftovers are never deleted automatically** — removal requires **Delete selected (N)** confirmation. Optional forced batch removal for checked locked items (enabled by the "Allow forced batch removal for locked files (checked items only)" option) is available through the review checkbox or the **Force selected (N) (restart)** button, each with its own confirmation; locked checked files are scheduled for deletion on restart via `RestartReplace` while temporarily writable, original attributes are restored only if deletion is skipped or fails, and unchecked items are still never touched. `Software\Bleep\Recovery` paths are recognized case-insensitively in every hive.

**Limitations:** only currently loaded user hives and profile Desktop/Start Menu Programs folders are scanned; offline profiles and redirected OneDrive-known-folder locations are not resolved separately.

## Leftovers

The post-removal in-depth leftover scan is an optional GUI setting (default on, can be disabled). After deregistration, owned cleanup checks folders, shortcuts pointing into the install location and `App Paths` keys. Checked leftovers are never deleted automatically; the user reviews and confirms via **Delete selected (N)**. The manifest it writes under `HKCU\${REG_KEY}\Recovery\Owned-{GUID}` (with `REG_KEY` generated from `bleep.conf`) before acting is deleted when the operation ends; it cannot restore arbitrary deleted data. Review [rule findings](RULE-SCHEMA.md) independently of the uninstall result.
