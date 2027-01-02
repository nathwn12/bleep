# Historical Windows CLI measurements

**Measured:** 2026-12-27 on Windows 10 1607 (build 14393) or Windows 11 x64, AMD Ryzen 7 5800X (8C/16T), sequential runs, warm OS registry/icon cache, no GUI launched, no uninstall executed. Host inventory: **463 apps** (430 HKLM ARP, 30 HKCU ARP, 3 MSI-only; 554 ARP keys, 291 MSI products, 178 non-empty `DisplayIcon` values).

**Scope:** The tier table covers a 2,303,488-byte development binary. A later optimized build recorded 158.74 ms median wall time and 109 ms median internal time for `--ultra-fast --json` over five runs. Neither series establishes release performance. These figures predate the 0.1.0 rebrand and are superseded for current release claims; identity and version are now generated from `bleep.conf` via `scripts/sync-config.ps1`.

**Timing method:** PowerShell `System.Diagnostics.Stopwatch` around `Process.Start` → stdout EOF + `WaitForExit()` (includes ~13–15 ms process startup, JSON serialization and stdout write). `scan elapsed_ms` is the in-process `run_scan` clock reported in the JSON.

## 1. CLI tier timings (5 runs each)

Command pattern: `.\build\bleep-cli.exe <TIER> --json`

| Tier | Median wall (ms) | Min–max (ms) | Median scan `elapsed_ms` | Apps | Findings | JSON bytes |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| `--ultra-fast` | **118.50** | 117.71–127.75 | 99 | 463 | 463 | 421,865 |
| `--fast` | **143.13** | 132.81–153.75 | 125 | 463 | 571 | 454,575 |
| `--default` | **231.87** | 225.74–239.53 | 213 | 463 | 1,002 | 545,147 |
| `--deep` | **298.75** | 293.24–312.92 | 279 | 463 | 1,541 | 676,924 |

Measured tier deltas (median scan `elapsed_ms`): ultra-fast → fast **+26 ms**, fast → default **+88 ms**, default → deep **+66 ms**.

### Startup and output-format overhead (5 runs each)

| Command | Median wall (ms) | Min–max (ms) | Stdout bytes |
| --- | ---: | ---: | ---: |
| `--version` | 15.12 | 14.62–23.02 | 16 |
| `--help` | 16.35 | 15.55–18.73 | 1,008 |
| `--ultra-fast` (text) | 118.79 | 113.03–131.53 | 13,593 |
| `--ultra-fast --json` | 118.50 | 117.71–127.75 | 421,864 |
| `--deep` (text) | 295.15 | 291.06–307.13 | 18,745 |
| `--deep --json` | 298.75 | 293.24–312.92 | 676,924 |

Text and JSON medians differed by less than 4 ms. These runs did not isolate serialization cost.

## 2. Native preflight only (no launches, no writes)

Harness: a tiny C program with `#include "native/cleanup.c"`, fed a UTF-16LE TSV of `(source, name, uninstall_string, install_location)` extracted from `--ultra-fast --json`. Calls `bleep_uninstall(0, src, name, cmd, 0)` and `bleep_force(0, src, name, loc, 0)` for all 463 apps. Compile command:

```powershell
clang -O2 -municode -o preflight.exe preflight.c -ladvapi32 -lshell32 -lshlwapi -lmsi -lwintrust -lcrypt32 -lole32 -luuid -luser32
```

| Preflight mode | Median wall (ms) | Min–max (ms) | Median in-process work (ms) |
| --- | ---: | ---: | ---: |
| none (TSV parse only) | 13.08 | 12.87–22.68 | 0.11 |
| `bleep_uninstall(...,0)` only | 29.70 | 29.42–34.11 | 16.99 |
| `bleep_force(...,0)` only | 41.32 | 40.49–43.92 | 28.35 |
| **both (all 463 apps)** | **58.24** | 56.51–64.14 | **43.52** |

Eligibility counts (identical on all 5 runs):

| Preflight | Eligible | Unsupported | Return-code breakdown |
| --- | ---: | ---: | --- |
| `bleep_uninstall(...,0)` | **75** | **388** | `-21`=3 (empty cmd), `-22`=383 (unparseable/MSIEXEC cmd), `0`=5 |
| `bleep_force(...,0)` | **9** | **454** | `-11`=365 (empty InstallLocation), `-12`=80 (unsafe path/name), `-15`=3, `-16`=1, `-25`=2 (app windows open), `0`=3 |

## Historical profiling

A C replay of MSI deduplication took 37.56 ms for 74,973 comparisons and 7.80 ms with precomputed lowercase strings. Another replay measured 26.95 ms for MSI enumeration and property queries (291 products, 865 queries). These isolated costs cannot be added to predict end-to-end savings.

## Trace shortcut prefilter tradeoff

The native trace scan (`scan_lnk_dir` in `native/trace.c`) prefilters shortcut filenames before `verified_path` and the ShellLink COM load: a shortcut is only opened when its filename contains the app name, any app-name token of length ≥ 4, or the install-dir leaf (mirroring `src/scan.blood` token matching). Accepted tradeoff: a renamed shortcut whose filename shares no such token is skipped even if its target points under the install dir. One carve-out: direct `.lnk` children of a qualified vendor folder bypass the filename prefilter under the target/working-directory-under-install-dir gate (`emit_vendor_siblings` in `native/trace.c`), so ancillary shortcuts in such folders (e.g. "Console RAR manual" for WinRAR) still surface as their own rows. The miss now scopes to shortcuts outside such folders, non-direct children, and subdirectories without a primary match. Standard shorteners (app name, "Git Bash", vendor folder names) all pass the filename path; deliberately renamed launchers are the only known miss. This removes the per-file COM cost for every non-matching `.lnk` in Start Menu/Desktop roots, the dominant trace-scan cost on machines with many shortcuts.

## Comparing a new build

Record version, executable size, OS, inventory counts and cache state. Run each tier five times with JSON output, rotating tier order. Compare wall time separately from `elapsed_ms` and check inventory and findings before attributing differences to an optimization. Measure Store enumeration and GUI startup separately.
