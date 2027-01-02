# Bleep 0.1.1 capabilities

Use [Windows uninstall workflows](UNINSTALLERS.md) to choose a removal method. This table describes the implementation. [Historical timings](PERFORMANCE.md) cover earlier builds and are superseded for 0.1.1. This page describes the 0.1.1 local release candidate. Product identity, version, AppId and registry paths come from `bleep.conf` via `scripts/sync-config.ps1` (generated `generated/identity.blood`, `generated/identity.h`, `generated/icon_embed.h`, `generated/installer.inc.iss` and `package.blood` sync); internal recovery value names/tags keep a stable `Bleep` prefix for compatibility. **Windows 10 1607 (build 14393)+ or Windows 11 x64 (AMD64 runtime):** `bleep.conf` sets `min_os = "10.0.14393"`, the installer enforces `MinVersion=10.0.14393` and `ArchitecturesAllowed=x64compatible`, and the portable edition's native `native/osguard.c` guard requires build >= 14393 on AMD64 (refusing non-AMD64 with a clear message). `x64compatible` permits ARM64-with-x64-emulation installs, but the supported runtime is x64 only.

| Surface | Behavior | Limit |
| --- | --- | --- |
| Desktop inventory | Reads machine and user Add/Remove Programs (ARP) registrations and Windows Installer products, with MSI publisher/date/size fallbacks and Microsoft publisher normalization. | A portable app without registration may be absent. In the GUI, entries with no registry size are filled by a chunked install-folder sum (see Folder sizes); the CLI report stays registry-only. |
| Store | The Store view (View → Microsoft Store apps) loads packages asynchronously. Removal uses the full package name. | Provisioned inventory depends on elevation and API support. See [Store notes](APPX-NOTES.md). |
| CLI scans | `--ultra-fast` inventories apps. `--fast` also checks install locations and shortcuts. `--default` and `--deep` both call `universal_scan`. | The latter two retain distinct report labels. Neither promises an exhaustive disk scan. |
| Inventory cache | None shipped. Every fire reads the ARP registry live (parallel workers); MSI fallbacks run live every scan. | An inventory snapshot cache was measured slower warm than live reads on the reference machine, so it was removed and no speed is claimed. A stale cache file from an older build is deleted by a one-time legacy sweep on the next scan. Icon/shortcut disk caches are not shipped. |
| Folder sizes (GUI) | Entries without a registry size are filled by bounded install-folder tree sums on a background tick, progressively; the footer names the total only when sizing completes ("N programs of X size in total") and counts any still-unknown sizes. | Folders that cannot be fully walked — reparse points, protected or shared/generic roots, budget caps — stay unknown, and sibling apps sharing one folder each show the full shared total. Computed in memory each launch; nothing is persisted. |
| Leftovers | The post-removal in-depth leftover scan is an optional GUI setting (default on, can be disabled). Per-app scans examine folders, shortcuts, registry entries, services, tasks and matching [rules](RULE-SCHEMA.md). Findings carry confidence and risk. | A name match alone cannot prove ownership. Checked leftovers are never deleted automatically: the user reviews and confirms via **Delete selected (N)**. |
| Standard removal | Uses a verified MSI product or a registered vendor command. The UI can request a restore point before supported operations. | Vendor prompts and failures remain possible. If a requested restore point fails, that operation stops. |
| Force removal | Sends the verified folder to the Recycle Bin and deletes the registration, taking a Windows restore point first when that preference is on (stopping if it fails). Forced batch removal is available via GUI multi-select **Force Removal**, CLI `--force-batch` (`--yes` required to execute), and the installer uninstaller's **Force selected (N) (restart)** (checked items only; locked checked files scheduled for deletion on restart, `Software\Bleep\Recovery` records preserved, unchecked items never deleted). Checked leftovers are never deleted automatically; the user confirms via **Delete selected (N)** after reviewing. | The folder is recoverable from the Recycle Bin until emptied; a restore point does not restore user data. |
| Batch | Processes resolved entries sequentially and reports individual results; `--force-batch` checks force quarantine eligibility without launching vendor uninstallers. Rule packs pass `safe_rule()` (literal drive-absolute paths, declared env tokens, app-specific HKCU/HKLM/HKCR keys; system/Microsoft/class/uninstall/Run trees rejected). | The CLI resolves names from desktop scan results. Read each result even if the process exits successfully. |
| Restart | Records checks under the configured `REG_KEY\RestartChecks` hive and compares boot identity. The force review can offer scheduled deletion after a blocked move. | No automatic reboot or automatic resumption of a vendor uninstaller. |

## Documentation capture mode

`--screenshot-dir <dir>` renders a deterministic documentation screenshot
into `<dir>` (`screenshot.png` from the hidden GPU window; in this repo
`docs/screenshot.png`, 113,410 B, SHA-256
`16477115A3D1374A43CA564B19EECD764B47EB52DC70FD071A006DC2601CCA77`).
It uses an 18-entry fixed generic `Vec<AppEntry>` fixture of everyday public
app names (Discord, Spotify, Steam, Brave, Visual Studio Code, etc.) with
fixed neutral versions, sizes and dates — no real ARP/Store enumeration, no
host paths, usernames or owner-specific data, no visible window or focus
steal, no removal/scan/trace, and no host state mutation. It is not an
owner-driven real-app verification pass.

## Interpreting results

Registration disappearance, folder removal and leftover cleanup are separate outcomes. Quarantine alone keeps the original bytes on disk. Recycling moves them to the Recycle Bin, which can still consume space. Check the remaining paths and recovery status before reporting a complete removal.

The implementation is split across [src/scan.blood](../src/scan.blood), [src/ui/ui.blood](../src/ui/ui.blood), [src/batch.blood](../src/batch.blood) and [native/cleanup.c](../native/cleanup.c).
