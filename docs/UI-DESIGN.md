# bleep UI Design Spec — dense, scan-only desktop

> **Historical UI record.** The findings, line numbers and priorities below refer to the earlier snapshot. See the [0.1.0 workflow](PRODUCT-THESIS.md). In the findings footer, **Delete selected (N)** sits beside **Close**. N counts selected items. Bleep schedules a 50 ms delay so the busy state can paint, then runs cleanup synchronously. The window can stop responding until cleanup returns.

Target: `src/ui/ui.blood` on `pkg/ui` 0.1.0 (Blood 0.0.25), 1120×720 pt. Benchmark: Geek Uninstaller 1.6.1.201 dense table. Clean-room: no Geek assets or strings.

## 1. Principles

1. **Density over chrome.** The table owns ≥65% of height (~15 rows visible); stat cards shrink to a 52 pt KPI strip.
2. **Scan-only honesty.** Labels state what happened: `SCAN`, `SCAN-ONLY`, `nothing is deleted`, `protected roots enforced`. No removal/upgrade affordances. Before a scan, counts are `0` with an actionable empty state. Tiers are additive surfaces; switching tier never silently rescans.
3. **Blood-themed restraint.** Obsidian surfaces; crimson only for CTA, active tab, focus ring; risk hues only on badges. No gradients or shadows.
4. **Ergonomics.** Tab order follows visual order; 1 pt `UI_BORDER` selection/focus outline (3.01:1 vs panel, WCAG 1.4.11). Hover never solely carries state.

## 2. Color tokens

All `ui.Color.srgb(r,g,b,1.0)`; WCAG 2.x relative-luminance ratios.

| Token (role) | Hex | `srgb(r,g,b,a)` |
| --- | --- | --- |
| `UI_OBSIDIAN` canvas | `#0B0708` | `srgb(11,7,8,1.0)` |
| `UI_PANEL` panel | `#170D0F` | `srgb(23,13,15,1.0)` |
| `UI_ROW_ALT` odd row | `#1D1013` | `srgb(29,16,19,1.0)` |
| `UI_ELEVATED` elevated | `#221215` | `srgb(34,18,21,1.0)` |
| `UI_HOVER` hover | `#2E171C` | `srgb(46,23,28,1.0)` |
| `UI_CRIMSON` primary | `#C61826` | `srgb(198,24,38,1.0)` |
| `UI_CRIMSON_HI` CTA hover | `#CE1B2A` | `srgb(206,27,42,1.0)` |
| `UI_CRIMSON_PRESSED` pressed | `#8A101B` | `srgb(138,16,27,1.0)` |
| `UI_CRIMSON_DARK` MSI | `#58100A` | `srgb(88,16,10,1.0)` |
| `UI_AGG_C` danger | `#F87171` | `srgb(248,113,113,1.0)` |
| `UI_MOD_C` moderate | `#FBBF24` | `srgb(251,191,36,1.0)` |
| `UI_SAFE_C` safe | `#4ADE80` | `srgb(74,222,128,1.0)` |
| `UI_BONE` text primary | `#F5E9E9` | `srgb(245,233,233,1.0)` |
| `UI_MUTED` text secondary | `#B89298` | `srgb(184,146,152,1.0)` |
| `UI_BORDER` border | `#AA3642` | `srgb(170,54,66,1.0)` |
| `UI_BORDER_SUBTLE` divider | `#482027` | `srgb(72,32,39,1.0)` |

**Verified WCAG ratios:** `UI_BONE` on obsidian/panel/row-alt/elevated/hover = **16.90/16.09/15.60/15.20/14.11:1**; `UI_MUTED` on same = **7.25/6.91/6.69/6.52/6.06:1**; `UI_BONE` on crimson/crimson-hi/pressed = **4.98/4.64/8.16:1**; `UI_AGG_C`/`UI_MOD_C`/`UI_SAFE_C` on panel = **6.90/11.43/10.95:1**, with `UI_OBSIDIAN` badge ink = **7.24/12.00/11.50:1**; `UI_BORDER` on panel/obsidian = **3.01/3.16:1** (1.4.11 AA). Fixes current `UI_CRIMSON_HI=(232,44,60)` (**3.65:1**, fails AA with `UI_BONE`) and `UI_LINE=(72,32,39)` (**1.37:1** vs panel).

## 3. Typography (`ui.Font.sized(pt, face)`)

| Role | Pt | `FACE_*` | Color |
| --- | --- | --- | --- |
| Brand `BLEEP` | 22 | `FACE_BOLD` | `UI_BONE` |
| Section / KPI label | 9.5 | `FACE_SEMIBOLD` | `UI_MUTED` |
| KPI value | 18 | `FACE_BOLD` | `UI_BONE` / `UI_CRIMSON` |
| Column header | 10 | `FACE_SEMIBOLD` | `UI_MUTED` |
| Row title | 12 | `FACE_SEMIBOLD` | `UI_BONE` |
| Metadata, chips, buttons | 10.5 | `FACE_REGULAR` / `FACE_MEDIUM` | `UI_MUTED` |
| Evidence / install path, uninstall cmd | 10 | `FACE_MONO` | `UI_MUTED` |
| Version / row numerals | 10 | `FACE_TABULAR_MONO` | `UI_MUTED` |
| Status bar | 10 | `FACE_MONO` | `UI_MUTED` |

No text below 9.5 pt; `text_trim: .Cap` on 12 pt titles.

## 4. Layout grid (1120×720)

Root `v.col("root", ui.Box { w: .Fill, h: .Fill, gap: 8.0, style: root })`, `root = ui.Style { bg: .Some(UI_OBSIDIAN), pad: ui.Insets.all(12.0), .. }`. Content **1096×696** = 6 bands + 5×8 pt gaps.

| Band | H | Y | Construction |
| --- | --- | --- | --- |
| Header | 44 | 12 | `row .Center` gap 12: sigil 24×24 r6, wordmark 22 pt, tag 11 pt, spacer `.Fill`, `search` 280×30, `EXPORT JSON` 30, `EXIT` 30 |
| Tier bar + CTA | 40 | 64 | `UI_PANEL`+1 pt `UI_BORDER`, r8, `pad: xy(10,6)`, gap 8: "DEPTH", 4 tiers + `SCAN`, all `Fixed(28)` |
| Stat cards | 52 | 112 | 4×268 pt, gap 8, `UI_PANEL`+1 pt `UI_BORDER`, r8, `pad: all(10)`, gap 2: 9.5 pt label + 18 pt value (APPS / FINDINGS / SURFACES / ms) |
| Tabs + chips | 32 | 172 | `FINDINGS (n)`, `INSTALLED APPS (n)` 28 pt (active `UI_CRIMSON`); spacer; `ALL/SAFE/MODERATE/AGGRESSIVE` 24 pt |
| Table | **464 (Fill)** | 212 | `UI_PANEL`+1 pt `UI_BORDER`, r8, `clip_children: true`, pad 0: 26 pt header (`UI_ELEVATED` + bottom 1 pt `UI_BORDER_SUBTLE`) + **438 pt** viewport |
| Status | 24 | 684 | Left `N programs of M findings · mode=deep · surfaces=7 · 42 ms`; right `SCAN-ONLY · nothing is deleted · protected roots enforced` |

Inner width = 1096 − 2 border − 2×8 row pad = **1078 pt**; 438 / **28 pt row** = 15.6 visible rows.

## 5. Dense row anatomy (28 pt, gap 0)

`v.list("rows", ui.Box { w: .Fill, h: .Fill, style: row_area }, ui.ListAt { first, end, anchor, top, sticky: .None, count }, ...)`. `View.list` ignores `Box.gap`; rows: `pad: Insets.xy(8,0)`, `align: .Center`, `clip_children: true`, `inherit_hover: true`, even `UI_PANEL`/odd `UI_ROW_ALT`, `hover_bg: UI_HOVER`, `pressed_bg: UI_CRIMSON_PRESSED`, 1 pt `UI_BORDER` when selected.

- **Findings** (74+84+280+Fill(468)+140+4×8 = 1078): badge 64×18 r4 (`risk_color(f.risk)` fill, `UI_OBSIDIAN` ink, 9 pt bold); kind 84 pt (`kind_name`, 10 pt mono); name 280 pt (12 pt semibold `UI_BONE`); path `Fill` (10 pt mono, left-clipped); source 140 pt (`f.evidence` — `Finding` has no `source` field, 10 pt).
- **Installed Apps** (24+250+180+90+Fill(272)+44+170+6×8 = 1078): tile 24×24 r5 (`UI_ELEVATED`+1 pt `UI_BORDER`, initials of first two words of `a.name`, 11 pt bold `UI_BONE`); name 250 pt (12 pt semibold); publisher 180 pt (10.5 pt); version 90 pt (10 pt tabular mono); location `Fill` (10 pt mono, left-clipped); MSI badge 40×18 `UI_CRIMSON_DARK`+`UI_BONE` 9 pt when `a.msi`; uninstall cmd 170 pt (10 pt mono, right-clipped `a.uninstall_string` or `a.quiet_uninstall`).
- **Truncation:** no ellipsis API; add `clip_tail(s,n)` (prefix+`…`) for names/publishers/commands and `clip_head(s,n)` (`…`+suffix) for paths on UTF-8 char boundaries (~6.2 pt/char mono, ~6.5 pt/char sans). Selected row's full path/command appears in the status bar.

## 6. Interactions

Add `UiMsg`: `Search{text}`, `RiskFilter{risk}`, `Sort{col}`, `Select{row}`, `ExportJson`, `FocusSearch`, `PerformScan`; `UiState`: `query`, `risk_filter: u8`, `sort_col: u8`, `selected: u64`, `scanning: bool`, `status: str`.

- **Live search:** `v.text_field("search", "Type to find a program...", ui.TextField{value: s.query, ..ui.TextField{}}, ui.FieldSpec{w: .Fixed(280.0), h: .Fixed(30.0), style: search_style, ..ui.FieldSpec{}}, |move c| UiMsg.Search{text: c.text})`. Case-insensitive filter across name/publisher/install_location/uninstall_string/path/evidence in active tab; `selected = 0`.
- **Tier switch:** `SetMode` updates `s.mode` and status (`mode=deep · press SCAN`); never rescans or clears results.
- **SCAN feedback:** `RunScan` sets `scanning = true`, `status = "SCANNING…"`, `cmds.send(PerformScan)` so one frame paints the busy state; `PerformScan` runs `expand_rules(builtin_rules())` + `run_scan`, stores `s.report`, sets `scanned = true`, `scanning = false`, `selected = 0`.
- **Chips / tabs / sort:** risk chips affect Findings only; `Tab` preserves `s.query`; column headers cycle `Sort` over name / publisher / version / location with `▲/▼`.
- **JSON export:** `ExportJson` calls `render_json(report)` + `std.sys.Fs.write_text("bleep-report-$mode.json", body)` in CWD (no file dialog; `run_gui` already needs `std.sys.Fs`), reporting path/error in `s.status`.
- **Keyboard:** `v.key(.Enter, ui.Mods{}, RunScan)`, `v.key(.Escape, ui.Mods{}, Quit)`, `v.key(.Char{ch:102u32}, ui.Mods{ctrl:true}, FocusSearch)` → `cmds.focus(ui.key("search"))`. Escape clears a non-empty query first, else quits. `View.key` matches before native Tab/Enter; if Enter conflicts with the focused field, focus `ui.key("scan")` initially.

## 7. Gaps vs prototype `src/ui/ui.blood`

**P0:** (1) `v.scroll("results")` → `v.list`+`ui.ListAt`, 28 pt rows, 26 pt column header, alternating/hover/selected tint; (2) header `search` + live filter on both tabs; (3) 24 pt status bar (counts, mode, surfaces, elapsed, safety) replacing footer `txt`; (4) token fixes (`UI_CRIMSON_HI`→`#CE1B2A`, `UI_MUTED`→`#B89298`, `UI_LINE`→`#AA3642`; add `UI_ROW_ALT`, `UI_HOVER`, `UI_CRIMSON_PRESSED`, `UI_ELEVATED`); (5) `View.key` bindings + two-turn `cmds.send` scan feedback.

**P1:** (6) initial tile, MSI badge, source column, `clip_head`/`clip_tail`; (7) risk chips, sort by existing fields, selected full path in status; (8) `EXPORT JSON` via `render_json` + `Fs.write_text`.

**P2:** (9) `Size`/`Installed On` columns and "`N programs of M GB size in total`" need new `AppEntry` fields in `src/types.blood` + `src/scan.blood` (outside UI-only scope); (10) real icons need image upload/external slots beyond `pkg/ui` 0.1.0 — initials tile substitutes; (11) `ui.kit.menu_with` menu and file picker deferred.

## 8. Verified `pkg/ui` API constraints

`blood show --sig` confirms `ui.app.run(title, w, h, move state, draw: |S, mut ui.View<Msg>| -> (), on: |mut S, move Msg, mut ui.Cmds<Msg>| -> ())` — `draw` takes state by value (mutate via `UiMsg` in `on`); no raw key hook, so `View.key<Msg>(mut v, key: ui.KeyIn, mods: ui.Mods, move msg: Msg)` is the shortcut API (`.Enter`, `.Escape`, `.Char{ch:u32}`; `ui.Mods{ctrl,cmd,shift,opt}`). `View.text_field<Msg>(mut v, key, label, f: ui.TextField, spec: ui.FieldSpec, send: |move ui.FieldChange| -> Msg)`; `View.list<Msg>(mut v, key, b: ui.Box, at: ui.ListAt, body)` with `ui.ListAt{first,end,anchor,top,sticky,count}` (uniform rows, viewport read). `ui.Style`: `bg`, `hover_bg`, `pressed_bg`, `border`, `border_w`, `color`, `font`, `radius`, `pad`, `clip_children`, `inherit_hover`, `text_trim`; `ui.Box`: `w/h: ui.Sizing`, `gap`, `align`, `pad`, `style`; `ui.Insets.xy(x,y)`/`.all(pt)`. `ui.Cmds.focus(ui.key(str))`, `cmds.send(Msg)`, `cmds.quit()`; `ui.Color.srgb(r:u8,g:u8,b:u8,a:f32)`; `ui.Font.sized(size_pt:f32,face:u8)`; `FACE_REGULAR/MEDIUM/SEMIBOLD/BOLD/MONO/TABULAR_MONO`. **Absent:** ellipsis, image decoder (`ui.ImageId` = `none()`/`external(slot)`), file dialog, sortable table; `ui.app.run` is dark by default.
