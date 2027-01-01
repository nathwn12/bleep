# Changelog

## Unreleased

W2 CLI round:

- `--portable PATH`: recycle an explicit portable-app folder after dry-run preview (protected/shared folders and folders without a top-level executable are refused).
- `--winget-uninstall ID`: exact-id uninstall through the absolute System32 `winget.exe`, with list/command preview.
- `--undo GUID`: restore a quarantined folder by recovery tag across sessions; services and scheduled tasks are not restored.
- `--batch --silent`: prefer each app's `QuietUninstallString`, falling back to the Inno/NSIS heuristic only; the preview labels silent vs interactive per app.
- Standard batch now re-scans each target after removal and reports error-tier and possible-tier leftovers; possible-tier items are never auto-deleted.
- Store removal poll is bounded at about 120 s with split results (`1` removed, `2` still running, `-3` not found).
- Portable, winget, and undo mutations append JSONL audit lines to `%LOCALAPPDATA%\Bleed\logs\bleed-audit.jsonl`.

Main-window UI round (2026-12-28):

- The results list draws a visible scrollbar (proportional thumb at the right edge, drag to scroll; wheel scrolling unchanged).
- Entries without a registry size now fill in from bounded install-folder sums on a background tick, and the footer reports the total size once sizing completes, naming any sizes still unknown. Nothing is cached between launches.
- A lean search box in the footer shows the live type-to-find query with a clear button; typing anywhere still filters as you type, and Escape clears.

Bug-hunter fix round (2026-12-28):

- Cleanup manifests no longer accumulate: reused manifests are wiped at create, the shared `bleed-clean` tag root is deleted on full success, and chunked cleans use per-chunk manifest tags so later chunks cannot clobber earlier backups.
- Bleed's own `\Software\Bleed` artifacts are filtered from trace reports at every layer (native report, GUI state, batch filter) instead of being attributed to the cleaned app.
- Generic name tokens (`core`, `edge`, `node`, `rust`) no longer claim foreign services/tasks by substring; shared/suite install folders are not claimed at Verified/conf-2 on scan/trace paths.
- Force-removal ownership: a DisplayIcon file or arbitrary uninstaller exe under a folder no longer proves ownership alone (stem/uninstaller-shape evidence required).
- Vendor uninstall tracking: stub exits no longer declare false end states (grace + registration quiescence), dialog close no longer discards a running vendor handle, and a second vendor cannot spawn while one is tracked running.
- Chunked cleans ignore selection toggles while deleting; a stale trace cache key no longer makes reopened dialogs report "nothing detected".
- Bogus purge-tag refusal dropped from ~15 s to ~1.5 s (no service/process enumeration in orphan-root collection).

## [0.1.1](https://github.com/nathwn12/bleed/releases/tag/v0.1.1) · 2026-12-29

- Version bump to 0.1.1 (Windows file version 0.1.1.0), single-sourced from `theme.blood`.
- Folder-size batch now retries a transiently failed measure on a later sweep (up to three attempts) instead of settling as unknown forever; regression test added (246 tests).

## [0.1.0](https://github.com/nathwn12/bleed/releases/tag/v0.1.0) · 2026-12-28

First public release for Windows 10 and 11 x64.

- Find desktop and Store apps by typing in the inventory. Use the Action menu, right-click or keyboard shortcuts to start removal.
- Review grouped leftovers with one selection count. Files appear beneath their folders.
- Use **Delete selected (N)** beside **Close**. A busy label acknowledges the click and repeat clicks are ignored during cleanup.
- Force Removal can clean findings and recycle the installation folder automatically. Review the [recovery limits](README.md#what-can-be-recovered) before use.
- Windows file properties identify the executable as Bleed 0.1.0.0.
- Command-line removal: `bleed.exe --batch "App Name" --yes` runs the vendor uninstaller; add `--force-batch` for Force Removal without the window.
- Leftover tracing also probes install-folder stem names (no-space variants) for data folders and application registry keys.
- Built with Blood 0.0.25; `blood lint` reports no warnings.

Verified with `blood check`, `blood lint`, `blood test` (161 tests) and `pwsh -File .\build.ps1`. End-to-end CLI removal was exercised against a disposable test app — see [Measurements](docs/10WH.md) and the [release notes](RELEASE.md).
