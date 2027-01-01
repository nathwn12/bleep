# Product thesis: fast inventory, deliberate removal

Bleek 0.1.0 opens on desktop applications. Keep startup work small and reserve detailed inspection for the application the user chooses.

## Workflow

1. Search the desktop inventory (Microsoft apps included by default), toggle **View → Hide Microsoft apps**, or switch to **View → Microsoft Store apps**. Store enumeration starts only when requested.
2. Review the target and choose the registered uninstaller or, for eligible installations, force removal. Check registration again before treating removal as complete.
3. Review leftovers. A match is evidence for inspection, not permission to delete; checked items are deleted only after the explicit **Delete selected (N)** confirmation.

In the findings footer, **Delete selected (N)** sits beside **Close**. N counts checked items and requires a confirming click; Bleek schedules a 50 ms delay so the busy state can paint, then runs cleanup synchronously. The window can stop responding until cleanup returns.

**Recovery has limits.** Undo applies to the latest supported quarantine in the current process. It cannot reverse a vendor uninstall. See [removal and recovery](UNINSTALLERS.md).

## Design references

The [static analysis](REA-FINDINGS.md) and [earlier layout study](UI-GAPS.md) informed the separation between inventory and per-app review. Keep implementation, assets and rules independent of proprietary examples.

## Non-goals

- Aimless feature accumulation: no feature that is not inventory, speed, or per-app depth.
- Slow deep-by-default scans, unbounded recursive sweeps, or a global depth bar in the main window.
- Hunter Mode, installation monitoring, general registry cleanup, automatic reboot or resume of unfinished vendor uninstalls, quarantine purge, or automatic deletion of uncertain matches.
- Cross-platform support: **Windows 10 1607 (build 14393) or Windows 11, x64 only**.
- Gore, shock imagery, or Blood-themed violence in the UI — Blood is the implementation language and restrained accent, not the aesthetic.
- Telemetry, ads, startup bloat, silent deletion, or rule override of protected roots.

## Success criteria

These targets are for Windows 10 1607 (build 14393) or Windows 11 x64. [Historical CLI measurements](PERFORMANCE.md) from 2026-12-27 used 463 apps and a pre-existing binary. They do not establish GUI latency or release performance.

| Gate | Status |
| --- | --- |
| Startup to interactive inventory | ≤ 250 ms cold, ≤ 100 ms warm — **unmeasured** |
| ARP inventory scan | ≤ 100 ms — **99 ms in-process / 118.50 ms wall** (`--ultra-fast`) |
| Universal CLI scan | bounded and reported honestly in `elapsed_ms` — **213 ms in-process / 231.87 ms wall** for `--default` (`docs/PERFORMANCE.md:17`) |
| Async Store enumeration on the Store view only | Unmeasured |
| Click count | ≤ 2 clicks from an inventory row to the removal window, ≤ 3 clicks to a leftover checklist — **unmeasured** |
| Zero false-positive protected-root hits | across built-in rules, community packs, and adversarial path inputs — **unmeasured** |
| Zero idle cost | no scheduled task, no startup entry, no background process, zero network bytes — **unmeasured by runtime probe** |
