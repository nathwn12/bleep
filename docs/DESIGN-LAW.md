# Bleek design law

Deterministic rules: every situation below has exactly one prescribed
behavior. Behavior not covered here is a bug to file, not a judgment call.
Each law carries its check and its honest status against the implementation
(identity and version pinned only in `bleek.conf`, propagated by `sync-config.ps1`). Amending a law
requires amending this file and the pinning test in the same commit.

## Law 1 — Vendor first, scan after

Standard Uninstall fires the official or MSI uninstaller immediately.
Bleek then waits idle. The leftover scan starts only when the vendor
process has exited **and** the registration is gone. Vendor cancelled or
failed (still registered): bleek removes nothing, scans nothing, and says
so plainly.

Check: launch on worker thread; scan gated on vendor-exit + registration
gone. Status: holds.

## Law 2 — Force skips the vendor, deletes directly

Force Removal never launches the vendor uninstaller. The verified folder
goes straight to the Recycle Bin and the registration is deleted — there
is no quarantine stage and no pending folder state. When the restore
point preference is on, a Windows restore point is taken before any
mutation; if that fails, force removal stops before deleting anything.
The preference is opt-in and off by default, so default force removal
deletes immediately.

Check: force chain contains no vendor launch; restore-point failure
aborts (`-30`). Status: holds.

## Law 3 — Binary end-states; nothing vanishes silently

Every removal ends in exactly one state, said in plain words:

| State | Window |
| --- | --- |
| Nothing detected | Quick message, then the window closes (automatic; a manual rescan to zero closes too) |
| Detected N | Window stays; headline and note state N and what leftovers are |
| Cancelled / failed | "Still installed" — nothing removed, nothing scanned |
| Restart required | Says so; leftover scan deferred until after reboot |

Any count change between scans must be explained with before → after
numbers and the reason (for example: previously detected items no longer
exist on disk). Detected items never disappear without a note.

Check: `rescan_note` delta wording; auto-close predicates
(`swept_autoclose`, `skip_finalize_scan`). Status: holds in code and
tests; live GUI verification runs on owner-installed apps only.

## Law 4 — Fail-closed ownership

Deletion requires evidence beyond a name match: registration, path, or
linkage. **Override (2026-12-28): all detected matches start selected;
possible-tier matches are visually marked.** Ownership and
protected-root gates run before anything is listed, and the review tree
plus an explicit Delete click are the safeguard — unchecked-by-default
was friction that weakened the tool without adding safety. Unproven
ownership, protected roots, shared folders: refuse with the named
blocker. The native protected-root check is authoritative
and fails closed. Shared roots (Start Menu / Programs / Desktop roots,
AppData roots, drive roots, profile roots, the Program Files root) are
never candidates; only app-specific subfolders below them qualify, and
a vendor shortcut folder is removed only when empty after its checked
shortcut rows are cleaned; any remaining content stays and the item
fails with the reason named. User files in Desktop,
Downloads, and Documents are never leftover claims.

Check: protected refusals exit non-zero and name the blocker; dry-run
probes mutate nothing. Status: **known violation** — the Blood layer
(`types.blood` `is_protected`) fails open on short or malformed paths
where the native layer fails closed. The native backstop holds today;
mirroring it in Blood is tracked work.

## Law 5 — Nothing slow on the UI thread

Vendor launch, scans, and cleans run on workers or in bounded ticks
(16 items) behind a truthful busy note. Synchronous native removal calls
on the UI thread are allowed only as spawn-refused fallbacks.

Check: call-site audit of `handle_msg` arms. Status: **known
violation** — `OwnedCleanRun` still cleans the full checked set
synchronously in the handler. Moving it to worker/chunked ticks is
tracked work. A build shipping with an open P0 law violation must be
labelled pre-law in ARTIFACT-AUDIT.md; golden-state claims require zero
open violations.

## Law 6 — Measured, pinned, repeatable

Every performance claim names the binary SHA-256, version from `bleek.conf`, OS, inventory
count, and cache state; at least three trials; wall time and internal
`elapsed_ms` reported separately. Older numbers are labelled historical,
never release performance. Final measured SHA-256 digests for the released
artifacts are recorded in RELEASE.md and docs/ARTIFACT-AUDIT.md after the
final build; no invented or superseded values count as release evidence.

Check: `certutil` on the exact artifact before any claim. Status: holds
since artifact pinning; re-baseline every release.

## Law 7 — Universal or it doesn't ship

Any Windows 10 1607 (build 14393)+ or Windows 11 x64 desktop or Store app (AMD64 runtime). No hardcoded user paths —
environment and Known Folders only. UAC on or off, admin or plain: each
cell either works or refuses with a named reason, never a silent
failure.

Check: path-source audit; per-cell verification. Status: **partial** —
one Windows 11 cell verified (462 apps, zero errors); the Win10 and
UAC/elevation matrix is open. Until that matrix runs, the public claim
is downgraded to: Windows 11 verified on the development host; Windows
10 and elevation cells by construction, unverified.

## Law 8 — Free means free, clean-room means clean

Every capability ships without payment, license key, trial, or upsell.
No code or assets copied from Geek Uninstaller, Uninstall Tool, or Revo
Uninstaller; their documented behavior may inspire, the implementation
is original.

Check: no gating strings in shipped binary or docs; license is MIT.
Status: holds.

## Law 9 — Zero residue: clean, never pollute

Bleek's job is to remove; it must never add to the problem. Every
artifact bleek writes during an operation is deleted before the
operation reports complete — on success, failure, and cancel paths
alike: cleanup manifests and recovery keys (registry), quarantine
folders, temp dscan request/result files, extracted icon/font cache
files, stale per-index manifest entries. A manifest that must survive
to the end of its own operation (failure harvesting) is deleted the
moment that operation ends. The single declared exception is the
user's own preferences file (`%LOCALAPPDATA%\Bleek\view.ini`), which
is settings, not residue; everything under `Software\Bleek\Recovery`
must be empty between operations.

### Creation policy (owner directive, 2026-12-28)

Bleek uninstalls/removes; it does not create — with narrow, declared
exceptions that make the uninstaller work seamlessly. Every fire reads
the registry live. Allowed creations, and only these:

1. **Transient operation artifacts** — cleanup manifests and registry
   backups, dscan/store temp files, extracted icon/font temps.
   Deleted before the operation completes on every
   exit path (success, failure, cancel, error). A crash leaves at most
   one pid-named temp per surface, reclaimed by the dead-pid sweeps on
   next launch. Emptied parent registry keys (`Software\Bleek`,
   `Software\Bleek\Recovery`, `Software\Bleek\RestartChecks`) are
   deleted when their last record goes. `.bleek-{GUID}` quarantine
   folders are legacy-only: no writer remains (force removal recycles
   in place); the readers stay as a migration sweep for stranded
   state.
2. **No persistent cache.** An ARP inventory snapshot cache
   (`%LOCALAPPDATA%\Bleek\cache\inventory.tsv`) was tried and removed:
   on the reference machine warm reuse measured slower than the live
   parallel registry reads (load/parse overhead exceeds the saved
   value reads), so no speed is claimed and no cache is kept. A stale
   file from an older build is deleted by a one-time legacy sweep
   (`sweep_legacy_cache`); the old cache path stays self-filtered from
   scan/trace surfaces. Any future cache must first prove warm
   measurably faster than cold in `elapsed_ms` on identical machine
   state (Law 6) before it may ship.
3. **Preferences** — `view.ini` (settings, never residue; read paths
   must not create it).
4. **Minimal cross-reboot records** — RestartChecks boot-compare
   values and the OS pending-rename entry from a scheduled delete,
   deleted on reconciliation after reboot.

Forbidden: unbounded accumulation; stale artifacts attributed to other
apps; transients surviving completion; empty parent keys left behind;
creations with no reader or purpose (the former readerless Owned
manifest is deleted at operation end for exactly this reason).
Restore points remain an explicit opt-in safety action (default off),
OS-pruned, never silent.

Check: after any completed operation (including partial failures),
registry `Recovery` roots hold no manifest roots (quarantine
purge/restore records excepted), emptied `Software\Bleek` parents are
gone, the only file under `%LOCALAPPDATA%\Bleek` is `view.ini`, temp
holds no `bleek-*` runtime files from the
operation, and trace scans never report bleek's own artifacts as an
app's footprint.
Status: **holds for the transient surfaces** — the `bleek-clean`
shared-tag manifest accumulation is fixed (wipe stale contents at
create, delete the bleek-clean tag root after harvest on every path —
success, partial failure, and rc==0 — the count==0 native path deletes
the stale bleek-clean root outright, per-chunk manifest tags and the
bleek-clean fallback base in chunked cleans deleted at operation
end on success/failure/cancel via `bleek_delete_recovery_tag`, stale
TraceReport/FindingsReport values cleared on zero/alloc-failure paths,
rc==0 all-fail cleans harvested as failures at every caller, and
self-artifacts filtered from trace reports at every layer). Create-
failure paths delete their partially created manifest chain, the
busy-end helpers purge recorded chunk tags on every path, a startup
sweep reclaims ephemeral roots a killed process stranded,
RestartChecks drain deletes its emptied key and parents, dscan/store/
icon temps are deleted on completion and reclaimed by dead-pid sweeps
after a crash, and the view.ini load path no longer creates the file.
Still open: quarantine GUID recovery records persist between
operations by design (purge/restore, e.g. orphans whose quarantine
folder is gone); a process killed mid-operation can leave at most one
pid-named temp per surface until the next launch sweep.

## Brutal decisions (2026-12-28)

Owner directive: override whatever weakens bleek. Each decision below
overrides any earlier principle it conflicts with. Implementation is
tracked sprint work; this section is the order of battle.

1. **Snapshot-diff accuracy core.** Capture the full trace before a
   standard uninstall; leftover attribution is computed by diff
   (present before, present after), not by name guessing alone.
   Token/rule scans become supporting surfaces, not the oracle. This
   is how bleek closes the accuracy gap to monitored-install tools
   without a resident monitor.
2. **Profile-or-perish.** No new features until the ~1.4s/app trace
   floor is root-caused and under 500ms/app, or proven unfixable with
   measurement evidence. Batch force at 62s/50 apps is not competitive.
3. **Tagless batch trace-clean, restored.** Quarantine removal must not
   silently drop CLI batch trace cleaning: batch force cleans traces
   in-run under an ephemeral manifest deleted at exit (Law 9).
4. **Owner-driven GUI verification.** Real-app GUI passes are driven by
   the owner; agents observe logs and notes only (fixture ban stands).
   Until those passes exist, GUI behavior stays labelled unverified —
   no exceptions, no code-reading substitutes.
5. **Possible-tier selected** (Law 4 override above). Gates before
   listing; review tree and explicit Delete are the safeguard.

### Bounded carve-out: `--screenshot-dir` documentation capture

`--screenshot-dir <dir>` is a narrow documentation-capture mode for
UI-render screenshots only. It renders a deterministic generic
`Vec<AppEntry>` fixture (no ARP/Store enumeration, no personal data,
host paths, or user-specific versions) in a hidden window with the real native
chrome, then writes `screenshot.png` and `about.png` into `<dir>`.
The 18-entry fixture uses generic everyday public app names (Discord,
Spotify, Steam, Brave, Visual Studio Code, etc.) with fixed neutral
versions, sizes and dates for documentation rendering only; no visible
window is shown and no focus is stolen.
It performs no removal, scan, trace, or host state mutation, and skips all
startup side effects (preferences, recovery sweeps, restart checks, access
mode, refresh/icon/size/Store ticks). This carve-out does **not** count toward the owner-driven real-app verification passes in item 4; the fixture ban on behavior verification stays intact, and Law 4 is unchanged.
