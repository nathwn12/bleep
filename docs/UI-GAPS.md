# bleep UI/UX Gap Ledger

> **Historical UI record.** The findings, line numbers and priorities below refer to the earlier snapshot. See the [0.1.0 workflow](PRODUCT-THESIS.md). In the findings footer, **Delete selected (N)** sits beside **Close**. N counts selected items. Bleep schedules a 50 ms delay so the busy state can paint, then runs cleanup synchronously. The window can stop responding until cleanup returns.

The earlier prototype had workflow, timing, resizing and formatting issues. **P0** = ship blocker, **P1** = core UX/data missing, **P2** = polish. The brief called for a custom font, resize survival, native Win32 chrome, formatted displays, and depth scanning in a separate per-app uninstall window (Revo/Geek model).

## 1. Gap ledger

| # | Sev | Evidence | Impact | Fix direction |
| --- | --- | --- | --- | --- |
| G01 | P0 | Screenshot 2 `ELAPSED 205786000`; `src/scan.blood:474,527-528,533` assigns ns from `Clock.now()` to `elapsed_ms`; `src/ui/ui.blood:449,648`, `src/report.blood:60,162`, `src/theme.blood:68-70` print ms (`Clock.now` docs: nanoseconds). | All elapsed figures off 10⁶. | `/1000000u64` at `src/scan.blood:528` + test. |
| G02 | P0 | Screenshot 1 (~576 px): `BLEEP` wraps `B/lee/d`, header squeezed, status clipped. `src/ui/ui.blood:24-34` (10 fixed col widths), `350,377,419,445,453,647,690` (fixed bands, `search .Fixed(280)`, `ui.app.run(...,1120,720)`); zero `v.width()/height()/vp()`. | Flex children crush; fixed widths hold; mid-word wrap. | Min 720×480 via `WindowSpec.min`; 3 `v.width()` breakpoints; collapse columns; no wrap. |
| G03 | P0 | `src/ui/ui.blood:419-442` main-window `DEPTH`+4 tiers+`SCAN >`; `474-475` only tabs; `705` `Select` stores index; `src/scan.blood:473` global `run_scan`. | Inverted workflow: no Uninstall action, depth is global. Not Revo/Geek. | Inventory + `Uninstall` row action; depth in separate per-app window; auto-load. |
| G04 | P0 | `src/ui/ui.blood:343-408` custom obsidian header (wordmark, tagline, `EXPORT JSON`, `EXIT`), `411-442` pill tiers, `690` custom title; `docs/UI-DESIGN.md:3` fixed band stack. No menu/command bar, app icon, system accent/theme. | Dark web dashboard, not Win32; `EXIT` duplicates X. | Native standard window: `Toolbar`/menu, command bar, title icon, system accent, `WindowSpec.theme`; drop `EXIT`. |
| G05 | P1 | Screenshot 2 raw `MSI\{F4AA4A08-...}`; `src/scan.blood:202` `source:"MSI\$guid"`, `480` `path=app.source`, `evidence="ARP/MSI: ${app.source}"`; `src/ui/ui.blood:582-583`. | GUID wall hides the app. | Separate `product_code`; show `MSI: <ProductName>`; GUID in detail/JSON only. |
| G06 | P1 | `src/ui/ui.blood:70,79,179-654` only built-in `ui.FACE_*`; no `Window.font`/`FACE_USER` (`ui.app.run` exposes none); `win_shell_tests.blood:134` default DirectWrite `Segoe UI`/`Cascadia Mono`. | No custom face; mono on paths/commands/status = terminal look. | Via `Runner`, register `Window.font(FACE_USER, "Segoe UI Variable Text"/Display, weight)`; mono for paths/GUIDs. |
| G07 | P1 | `src/ui/ui.blood:85-110` `clip_tail/head` count graphemes (34/24/14/22/26/44/68/72/118 at `335,339,581-583,614-624,657`), not pixels; `text_trim` is vertical; `docs/UI-DESIGN.md:97` admits no ellipsis API. | Char budgets overflow narrow columns (`0 programs • 0 fi...`). | Width-aware `clip_px(v.measure_text)` + `clip_children: true`; full value in detail pane. |
| G08 | P1 | Screenshot 1 clips `SCAN-ONLY • nothing is deleted • protected roots enforced`; `src/ui/ui.blood:647-659` joins 6 fields into `clip_tail(summary,118)` + unconstrained literal. | Safety message unreadable compact. | Split status: left counts (`Fill`+`clip_px`), right short badge; `selected_detail` to detail pane. |
| G09 | P1 | `src/types.blood:31-40`, `src/report.blood:5-14` lack `size_bytes/install_date/display_icon/product_code`; `src/ui/ui.blood:517-524` no Size/Date cols; `446-449` raw ints; `docs/UI-DESIGN.md:93` defers. | 600 ungrouped rows, no size/date, no formatting. | ARP `EstimatedSize/InstallDate/DisplayIcon` + MSI; `fmt_bytes/int/date`; sortable Size/Date cols. |
| G10 | P1 | `src/ui/ui.blood:604-613` initials tile; `docs/UI-DESIGN.md:93,97` (`ui.ImageId` = `none()/external(slot)`, no decoder); `docs/REA-FINDINGS.md:20,22` `DisplayIcon` + icon cache. | Apps indistinguishable except two letters. | `ExtractIconExW` → bounded cache → `ui.ImageId.external(slot)`, initials fallback. |
| G11 | P1 | `src/ui/ui.blood:513` `sort-f-name` sends `Sort{col:0}`; `apps_order` only in Apps branch at `589`; Findings `566-587` insertion order. | Dead sort control; 600 flat findings, no grouping. | `findings_order` + group-by-app with counts; real sort indicator. |
| G12 | P2 | `src/scan.blood:3,137` silent 600 cap; `478,534` surfaces=1047 with no breakdown; `errors` (`477`) never populated. | Silent truncation; raw surface count meaningless. | `ScanReport.truncated` + banner; per-kind/risk breakdown. |
| G13 | P2 | `src/ui/ui.blood:690` `ui.app.run`; no `Runner/Shell/WindowSpec/min/on_change`; `ui.app.Runner` supports multi-window. | No second window, min size, or resize hooks. | `ui.app.Runner.open/next/send/close` + `Shell.on_change(WindowInfo)`. |
| G14 | P2 | `src/ui/ui.blood:314-316` only Enter (global `RunScan`), Escape, Ctrl+F; `663-674` silent `%TEMP%` export; bands `350,419,445,453,647` = 256 pt. | Enter in search scans; no F5/context menu; 244 pt table at 500 h. | Remove global Enter in fields; F5, double-click, context menu, save dialog; adaptive bands. |
| G15 | P2 | `src/ui/ui.blood:6-21` custom obsidian/crimson vs canonical Bleep palette (VOID/TILE/PANEL/LINE, CREAM/PALE/MAUVE text, BLOOD/DEEPRED ≤5% accent); `363-364` tagline, `474-475` uppercase tabs, `351-362` sigil. | Palette drift + web styling; wordmark breaks small. | Canonical tokens verbatim; 1 pt `LINE` dividers, title-case labels, real icon, accent on action/selection only. |

## 2. Confirmed bugs

1. **`elapsed_ms` ns→ms (P0):** `src/scan.blood:474` `started = Clock.now()`, `:527` `finished = Clock.now()`, `:528` `elapsed = finished - started`, `:533` `elapsed_ms: elapsed`. `Clock.now()` is nanoseconds; no `/1000000`. Breaks `src/ui/ui.blood:449,648`, `src/report.blood:60,162`, `src/theme.blood:68-70`.
2. **Dead Findings sort (P1):** `src/ui/ui.blood:513` sends `UiMsg.Sort`; `src/ui/ui.blood:589` calls `apps_order` only in Apps tab.
3. **Status bar overflow (P1):** `src/ui/ui.blood:648-658` caps summary at 118 chars, leaves `status-safety` unconstrained (screenshot 1).
4. **Silent 600-finding cap (P2):** `src/scan.blood:3,137` drops past 600 with no flag; `errors` never populated.
5. **No responsive geometry (P0):** `src/ui/ui.blood:690` hardcodes 1120×720 with no `min`; zero `v.width()`/`v.height()`/`v.vp()` calls; 10 fixed column widths (`24-34`) and `search .Fixed(280)` (`377`).

## 3. Target architecture split (Revo/Geek aligned)

**Main window — inventory:** native title bar + app icon + `File/View/Help` menu, command bar (`Refresh`, `Export`), search, KPI summary, sortable table `Icon | Name | Publisher | Version | Size | Installed On | MSI | Uninstall`, detail pane, `Uninstall` action (button/context menu/Enter). No depth selector or `SCAN >`; inventory auto-loads.

**Per-app depth-scan window — opened by `Uninstall`:** `<App> — Remove`; app header (icon, name, publisher, version, size, date, uninstall command), depth selector (`Quick/Moderate/Advanced/Deep` → `ScanMode`), `Scan leftovers` + `Run uninstaller`, grouped leftovers for that one app with checkboxes, risk, size, path, protected roots greyed out.

**Buildable now with `pkg/ui` 0.1.0:** `ui.app.Runner.open/next/send/close`, `Shell.window/window_with`, `WindowSpec` (`WindowKind.Standard { initial_size, min, toolbar, close, visible }`), `Shell.on_close`, `Shell.on_change(WindowInfo)`; `Window.font(FACE_USER, spec, weight)` (only after leaving `ui.app.run`); `v.width()/height()/vp()`, `v.measure_text`, `Style.text_trim:.Cap`, `ui.kit.menu_with`; `ui.ImageId.external(slot)` for icon slots (no decoder — pixels need Win32 extraction).

**Needs `src/types.blood`/`src/scan.blood`/`src/win32.blood`/`src/report.blood`:** `AppEntry`+`AppJson` `size_bytes/install_date/display_icon/product_code`; per-app `scan_app_leftovers(app, mode, rules)` (today `run_scan` is global); MSI GUID→friendly name in findings path/evidence (`src/scan.blood:202,480`); `Finding` grouping key + `ScanReport.truncated`; `ExtractIconExW` FFI. Deletion stays v2 (`docs/ROADMAP.md:29`); v1 shows the command under the `is_protected()` fence.

## 4. Responsive behavior matrix

`WindowKind.Standard.min`: **720×480** main, **640×480** per-app. Cache `WindowInfo.w/h/scale` via `Shell.on_change`; branch on `v.width()`.

| Viewport | Mode & chrome | Columns | Truncation | Status |
| --- | --- | --- | --- | --- |
| **576×500** | **Below min — unreachable.** Fallback: 40 pt bar (icon + 18 pt `BLEEP` + `.Fill` search + menu) | Card list: icon + Name + Size/Date; tap for detail | No wrap, `clip_px`, no h-scroll | Safety icon-only |
| **900×650** | Compact: 44 pt (icon + 20 pt `BLEEP` + 200 pt search + menu), 3 KPIs | Apps: Icon 24 + Name `.Fill` + Size 68 + Uninstall 80. Findings: Risk 56 + Name `.Fill` + Kind 72; rest collapsed | `text_trim:.Cap`, `clip_px`, `clip_head` paths, min col 48 pt | Counts + `SCAN-ONLY` badge |
| **1120×720** | Standard: 48 pt (icon + 22 pt `BLEEP` + 280 pt search + Export + menu), 4 KPIs | Apps: Icon 24 + Name 220 + Pub 140 + Ver 76 + Size 80 + Date 96 + MSI 40 + Uninstall 96. Findings: Risk 64 + Kind 80 + Name 240 + Path `.Fill` + Evidence 130 | Same; table ≥65% height, 28 pt rows, 26 pt header | Summary + full safety text |
| **1440×900** | Wide: 48 pt + labeled command bar, 4 KPIs + total-size subtitle | Add Install Location `.Fill` (Apps), Date/App `.Fill` (Findings); Name 300, Pub 200; group headers | Extra width to `.Fill`, never stretching fixed badges | Two-line detail pane + full safety text |

**Rules:** no wrap in header/KPI/column/cell/status; `clip_px(v.measure_text)` replaces char counts; `clip_head` paths/commands, `clip_tail` names; collapse right-to-left (Icon+Name+Action last); full value in detail pane/JSON.

## 5. Visual / native-fidelity checklist

- [ ] Custom face via `Window.font(FACE_USER, ...)` under `Runner`: Segoe UI Variable Text/Display (or licensed face), `Cascadia Mono` only for paths/GUIDs, tabular numerals, ≥9.5 pt, wordmark never wraps.
- [ ] Native Win32 standard window: app icon, min/max/close, `WindowSpec.min`, `Toolbar`/`File·View·Help` menu, no fake `EXIT` or custom header band.
- [ ] Fluent 8 pt grid, 4/8 pt radii, 1 pt `LINE` dividers, canonical Bleep palette (CREAM/PALE/MAUVE text, BLOOD/DEEPRED ≤5% accent), no gradients/shadows.
- [ ] Native controls: title-case buttons, clearable search, native list hover/select/pressed, context menu, checkboxes in per-app window.
- [ ] 24/32 pt real app icon from `DisplayIcon`/EXE with initials fallback; 8 pt icon-name gap.
- [ ] `WindowInfo.scale` DPI, `WindowSpec.theme` dark/light, system accent, WCAG AA ≥4.5 (re-verify `docs/UI-DESIGN.md:35` ratios on canonical tokens). No uppercase pill tabs, sigil, tagline, or mono status bar.

## 6. Prioritized execution order

| Wave | Work | Dependency |
| --- | --- | --- |
| **W0** | Fix `elapsed_ms` ns→ms (`src/scan.blood:528`) + test; `ScanReport.truncated` + cap banner. | None; hours. |
| **W1 (P0)** | `src/ui/ui.blood:690` → `ui.app.Runner`+`Shell`, `WindowSpec.min`, `on_change(WindowInfo)`. | Unlocks multi-window, min size, custom font, theme. |
| | Register custom font (`Window.font(FACE_USER,...)`); typography pass. | Needs W1. |
| | `v.width()` breakpoints + `clip_px` + column-collapse matrix. | Fixes resize squash. |
| **W2 (P0)** | Native title bar/menu/command bar; remove `EXIT` and main tier bar; auto-loaded inventory + `Uninstall`. | Fixes "not native" + half depth split. |
| | Second `Runner` window: per-app depth selector + grouped leftovers + checkboxes. | Completes Revo/Geek split. |
| **W3 (P1)** | `AppEntry`/`AppJson` size/date/icon/product_code; `fmt_*`; Size/Date columns + sorting. | `src/types.blood`, `src/scan.blood`, `src/report.blood`. |
| | `scan_app_leftovers`, MSI GUID→friendly name, `findings_order`, group-by-app. | `src/scan.blood`; removes GUID wall + flat 600 rows. |
| | `ExtractIconExW` → `ui.ImageId.external(slot)`, initials fallback. | `src/win32.blood`, `package.blood` FFI. |
| **W4 (P2)** | Keyboard (F5, Ctrl+F without Enter conflict, Enter/double-click, context menu), export dialog, detail pane, canonical palette/light-mode check. | Verify all 4 matrix sizes. |
