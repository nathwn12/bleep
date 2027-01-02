# Roadmap

## 0.1.1 · Bleep (local release candidate; unpublished)

- Repository layout cleanup (`src/`, `src/ui/`, `native/`, `tests/`, `scripts/`, `skills/bleep/SKILL.md`), single generated identity headers, updated build/CI/docs.
- Bug fixes: stale CLI banner branding, stricter rule-pack path/registry validation, stricter winget id validation, installer checked-directory ordering/attribute recovery handling, estimated-size singular wording.
- Local measured assets and release checklist are prepared; owner publish steps (commit, push, tag, GitHub release) remain.

## 0.1.0 · Bleep (published)

Bleep targets Windows 10 1607 (build 14393) or Windows 11 x64 (AMD64 runtime) and ships as both a portable edition (`bleep.exe` + `bleep-cli.exe`) and an installer edition (`bleep-setup.exe` built from `installer/bleep.iss`, including `generated/installer.inc.iss`). All identity and version values are generated from `bleep.conf` by `scripts/sync-config.ps1`. See the [usage guide](../README.md) for commands and [capabilities](CAPABILITIES.md) for coverage.

- **Inventory:** Search, sort and filter desktop registrations. Desktop apps include Microsoft by default; use **View → Hide Microsoft apps** to exclude them, and **View → Microsoft Store apps** to load Store packages asynchronously on demand.
- **Removal:** Use registered uninstallers, review a batch queue, or use multi-select GUI **Force Removal** / CLI `--force-batch` for eligible installations. [Removal safeguards](UNINSTALLERS.md) describe the limits of each path.
- **Review:** In the findings footer, **Delete selected (N)** sits beside **Close**. N counts checked items and requires explicit confirmation; optional auto in-depth leftover scanning is offered on removal and on installer uninstall. Bleep schedules a 50 ms delay so the busy state can paint, then runs cleanup synchronously. The window can stop responding until cleanup returns.
- **Scanning:** Keep discovery bounded and enforce protected paths for built-in and [external rules](RULE-SCHEMA.md).

## Research candidates

These ideas have no committed release date. External benchmarks describe other tools.

- NTFS MFT and USN change journal indexing for fast full-disk candidate lookup: `mftree` reports ~3.5M MFT records in ~1.7s ([mftree](https://github.com/winox-tools/mftree)); BuildXL demonstrates incremental journal consumption ([BuildXL `InProcChangeJournalAccessor.cs`](https://github.com/microsoft/BuildXL/blob/main/Public/Src/Utilities/Storage/ChangeJournalService/InProcChangeJournalAccessor.cs)).
- Broader surfaces: Prefetch, `Installer\UserData` product/folder traces, Steam/Oculus discovery, and bounded Program Files heuristics with a `>40` EXE rejection cap ([BCU](https://github.com/BCUninstaller/Bulk-Crap-Uninstaller), [C Cleaner Plus](https://github.com/Kiowx/c_cleaner_plus)).
- Rule-pack manifest with SHA-256 digests and optional PGP signatures; trusted-pack verification before load ([Tron](https://github.com/bmrf/tron/blob/master/README.md), [BleachBit](https://docs.bleachbit.org/cml/cleanerml)).
- Richer rule language: `ExcludeKey`-style exclusions, `Warning` strings, `RECURSE`/`REMOVESELF` semantics inspired by Winapp2.ini ([Winapp2](https://github.com/MoscaDotTo/Winapp2)) — must remain a superset of the current `Rule` schema.

## Longer-term ideas

- Quarantine and recovery management, including optional purge of quarantined folders after explicit review.
- Scripted automation: explicit allowlists, exit codes and CI-friendly `--json` output; broaden GUI batch to force quarantine and Store parity.
- Store/provisioned-package parity, Steam, Oculus and Scoop adapters ([BCU](https://github.com/BCUninstaller/Bulk-Crap-Uninstaller)).
- Community rule marketplace with signed releases and reproducible pack verification.

## Non-goals

- No telemetry, no bundled adware, no silent deletion, no rule override of protected roots.
- No Hunter Mode, installation monitoring, general registry cleanup, automatic reboot, resume of unfinished vendor uninstalls, or automatic deletion of uncertain matches.
- Not a fork of, or compatible with, Geek Uninstaller ([geekuninstaller.com](https://geekuninstaller.com/)) or Revo Uninstaller ([Revo manual](https://www.revouninstaller.com/online-manual/uninstaller)). The static clean-room REA analysis of Geek Uninstaller 1.6.1.201 is recorded in [docs/REA-FINDINGS.md](REA-FINDINGS.md).
