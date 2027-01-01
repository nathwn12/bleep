# Bleed 0.1.1 capabilities

Use [Windows uninstall workflows](UNINSTALLERS.md) to choose a removal method. This table describes the implementation. [Historical timings](PERFORMANCE.md) cover earlier builds.

| Surface | Behavior | Limit |
| --- | --- | --- |
| Desktop inventory | Reads machine and user Add/Remove Programs (ARP) registrations and Windows Installer products, with MSI publisher/date/size fallbacks and Microsoft publisher normalization. | A portable app without registration may be absent. In the GUI, entries with no registry size are filled by a chunked install-folder sum (see Folder sizes); the CLI report stays registry-only. |
| Store | The Store view (View → Microsoft Store apps) loads packages asynchronously. Removal uses the full package name. | Provisioned inventory depends on elevation and API support. See [Store notes](APPX-NOTES.md). |
| CLI scans | `--ultra-fast` inventories apps. `--fast` also checks install locations and shortcuts. `--default` and `--deep` both call `universal_scan`. | The latter two retain distinct report labels. Neither promises an exhaustive disk scan. |
| Inventory cache | None shipped. Every fire reads the ARP registry live (parallel workers); MSI fallbacks run live every scan. | An inventory snapshot cache was measured slower warm than live reads on the reference machine, so it was removed and no speed is claimed. A stale cache file from an older build is deleted by a one-time legacy sweep on the next scan. Icon/shortcut disk caches are not shipped. |
| Folder sizes (GUI) | Entries without a registry size are filled by bounded install-folder tree sums on a background tick, progressively; the footer names the total only when sizing completes ("N programs of X size in total") and counts any still-unknown sizes. | Folders that cannot be fully walked — reparse points, protected or shared/generic roots, budget caps — stay unknown, and sibling apps sharing one folder each show the full shared total. Computed in memory each launch; nothing is persisted. |
| Leftovers | Per-app scans examine folders, shortcuts, registry entries, services, tasks and matching [rules](RULE-SCHEMA.md). Findings carry confidence and risk. | A name match alone cannot prove ownership. Review paths before cleanup. |
| Standard removal | Uses a verified MSI product or a registered vendor command. The UI can request a restore point before supported operations. | Vendor prompts and failures remain possible. If a requested restore point fails, that operation stops. |
| Force removal | Sends the verified folder to the Recycle Bin and deletes the registration, taking a Windows restore point first when that preference is on (stopping if it fails). The GUI can clean selected traces. | The folder is recoverable from the Recycle Bin until emptied; a restore point does not restore user data. |
| Batch | Processes resolved entries sequentially and reports individual results. | The CLI resolves names from desktop scan results. Read each result even if the process exits successfully. |
| Restart | Records checks under `HKCU\Software\Bleed\RestartChecks` and compares boot identity. The force review can offer scheduled deletion after a blocked move. | No automatic reboot or automatic resumption of a vendor uninstaller. |

## Interpreting results

Registration disappearance, folder removal and leftover cleanup are separate outcomes. Quarantine alone keeps the original bytes on disk. Recycling moves them to the Recycle Bin, which can still consume space. Check the remaining paths and recovery status before reporting a complete removal.

The implementation is split across [scan.blood](../scan.blood), [ui.blood](../ui.blood), [batch.blood](../batch.blood) and [cleanup.c](../cleanup.c).
