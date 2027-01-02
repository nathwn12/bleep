# bleep UI/UX Audit — modern desktop practices

> **Historical UI record.** The findings, line numbers and priorities below refer to the earlier snapshot. See the [0.1.0 workflow](PRODUCT-THESIS.md). In the findings footer, **Delete selected (N)** sits beside **Close**. N counts selected items. Bleep schedules a 50 ms delay so the busy state can paint, then runs cleanup synchronously. The window can stop responding until cleanup returns.

Date: 2026-12-27. Scope: `src/ui/ui_main.blood`, `src/ui/ui.blood`, `native/caption.c`. No GUI or window was launched; all layout measurements came from hidden `ui.Scene` harnesses (`ui.Scene.open` + `step_outline_with` + `FakeShell` + `OutlineText`).

Design constraints at the time: canonical 16-token Bleep palette (WCAG text ≥4.5:1), lean 3-control home (Search · Menu · Uninstall), compact floating 196×296 pt dropdown (`src/ui/ui.blood`), fast/ultra-fast, no admin locks, no mode selection, no Scan Only, no AI slop / big gradients.

## 1. Researched practices and sources

| Priority | Rule / ID | Source | Applies to bleep |
| --- | --- | --- | --- |
| P0 | `virtualize-lists` — "Virtualize lists with 50+ items to improve memory efficiency and scroll performance" | `ui-ux-pro-max` `references/quick-reference.md:81` (`ux-guidelines.csv`, Performance, HIGH) | Yes: 120 rows/page, 463 after install, ~23 visible rows in a 675 pt viewport. |
| P0 | `Use ItemsRepeater for custom lists` — "Virtualizing layout with full control" | `ui-ux-pro-max` `stacks/winui.csv` (Performance, Medium; verified 2026-08-13), https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/items-repeater | Yes: equivalent to `ui.ListAt` / `ui.VList` in `pkg/ui`. |
| P0 | `main-thread-budget` — "Keep per-frame work under ~16ms for 60fps" | `quick-reference.md:82` (Performance, HIGH) | Yes: every row declares icon + 4–6 clipped text cells + separators on every frame. |
| P1 | `keyboard-nav` — tab order aligned with visual order, every action reachable without pointer | `quick-reference.md:27` (`ux-guidelines.csv`, Accessibility, HIGH); https://learn.microsoft.com/en-us/windows/apps/develop/accessibility ("Keyboard navigation — Ensure every part of your app can be operated with a keyboard"); https://learn.microsoft.com/en-us/windows/apps/develop/input/keyboard-interactions | Partially: F5, Ctrl+F, Escape, F10 context existed; Enter on selected row did not. |
| P1 | `focus-states` — visible focus indicator on every operable control; `pressed_bg` wins on keyboard focus-visible | `quick-reference.md:23` (Accessibility, HIGH); `blood guide ui` (`ui.Style`) | Yes: `row_sel` 1 pt BLOOD border + `pressed_bg` on rows, already zero-shift (verified below). |
| P1 | `color-contrast` — 4.5:1 normal text, 3:1 non-text UI (1.4.11) | `quick-reference.md:22`; https://learn.microsoft.com/en-us/windows/apps/develop/accessibility | Yes: measured below. |
| P1 | `icon-context-accessibility` (`icon-context`) — decorative icons beside visible text are hidden from a11y tree; icon-only controls need labels | `icons.csv` result 1 (`icon-context-accessibility`) | Yes: `app_icon` / `app_tile` beside visible name; caption glyphs are conventional Windows buttons. |
| P2 | `Stable Interaction States` / `Disabled state clarity` / `8dp spacing rhythm` | `references/pro-rules.md` (Interaction, Layout & Spacing) | Yes: 1 pt LINE dividers, 4 pt control / 8 pt container rhythm, disabled Uninstall/Prev/Next have no `on_click`. |
| P2 | `reduced-motion` — respect user motion preferences | `quick-reference.md:33` (Animation, HIGH) | Already satisfied: `w.prefer(.Instant)` in harnesses; no decorative animations in `draw_main`. |

Commands used (from `ui-ux-pro-max`):
`python scripts/search.py "Fluent list virtualization focus" --stack winui`, `"ItemsRepeater virtualizing" --stack winui`, `"virtualize lists lazy load" --domain ux`, `"keyboard focus navigation visible" --domain ux`, `"contrast accessibility disabled state" --domain ux`, `"reduced motion spacing" --domain ux`, `"icon button accessible label" --domain icons`, `"virtualize long list performance" --domain ux`, `"reduced motion spacing" --domain ux`.

Microsoft primary sources fetched:
- https://learn.microsoft.com/en-us/windows/apps/develop/ui/controls/items-repeater — "Use an ItemsRepeater to create custom collection experiences using a flexible layout system, custom views, and virtualization"; "it enables you to attach policy to build the experience you require. For example, you can define the layout to use, the keyboarding policy, the selection policy, etc."
- https://learn.microsoft.com/en-us/windows/apps/develop/accessibility — three pillars: programmatic access, keyboard navigation, color and contrast (4.5:1 normal text).
- https://learn.microsoft.com/en-us/windows/apps/develop/input/keyboard-interactions — keyboard efficiency and focus visuals for PC apps.

## 2. Code at audit time

| File:lines | Finding | Verdict |
| --- | --- | --- |
| `src/ui/ui_main.blood` (`draw_main`, `table_rows_window`, `one_row`) | Live `draw_main` declares only the `ui.VList` window (`s.rows.shown()`) inside `v.list("results-$start")`; native wheel input on the list container sends `UiMsg.Scroll` and advances `s.rows`. | **P0 — fixed live:** 1110→273/309 nodes at 588 pt, 1594→385/437 at 1200 pt (75% fewer nodes at top of page). |
| `src/ui/ui.blood` (`AppState.rows`, `UiMsg.Scroll`, `handle_msg`, `rebuild_rows`, `scroll_rows`) | `AppState` carries `pub rows: ui.VList` and `rows_view_h: f32`; `UiMsg.Scroll` advances the list offset, `UiMsg.RowsResize` rebuilds it on viewport-height change, and `rebuild_rows` runs on every order/page change. | **P0 — fixed live:** wheel, paging, search, sort, filters, refresh and Store loading all keep the index in sync. |
| `src/ui/ui_main.blood` (`draw_main` Enter key) | F5 refresh, Ctrl+F search, Escape menu-close, Enter on selected row (`UiMsg.Context`). | **P1 — fixed:** verified with `UxKeyApp` `ui.Scene` input test; zero layout shift. |
| `src/ui/ui.blood:27-31, 174-175, 670-684` | `ROW_H = 30.0`, `MAX_MAIN_ROWS = 120`, `ICON_CHUNK = 6`, `ICON_TICK_MS = 24`, `load_icon_batch` progressive 6 icons/turn. | Good; preserved verbatim. Icon slots are page-relative, matching `at.first..at.end` in `table_rows_window`. |
| `src/ui/ui.blood:411-430` (`flat_btn`) and `src/ui/ui.blood:518-545` (`menu_btn`) | Disabled controls drop `on_click`, use `TILE`/`PANEL` bg and `MAUVE` ink; `MAUVE` on `TILE` = 6.96:1, `MAUVE` on `LINE` = 4.71:1. Focus-visible uses `pressed_bg` (`LINE2`/`LINE`); active dot is `BLOOD`. | Good; compact floating dropdown and canonical palette unchanged. |
| `native/caption.c:244-266` (`bleep_asset`) / `native/caption.c:267-287` (`bleep_pref`) | Win32 caption/prefs/asset helpers; no UI layout. | No UI/UX defect in scope. |
| Palette contrast (measured sRGB) | CREAM on VOID 15.82:1; PALE on TILE 11.42:1; MAUVE on VOID 8.01:1; MAUVE on TILE 6.96:1; CREAM on DEEPRED 5.80:1; BLOOD selection border on LINE 4.22:1 (≥3:1 non-text). | Passes WCAG AA; canonical palette overrides any generic palette from the skill. |

## 3. Applied at audit time (in `draw_main`)

1. **Virtualized inventory rows (live)** — `src/ui/ui_main.blood` + `src/ui/ui.blood`:
   - `MAIN_ROW_H = 30.0`, `ROW_OVERSCAN = 4u64`, `visible_row_window(scroll_pt, viewport_h, count, over)` (pure math), `main_rows_new` / `main_rows_shown` using `ui.VList.from` + `ui.ListAt` (pkg/ui's ItemsRepeater equivalent).
   - `AppState` owns `pub rows: ui.VList` and `pub rows_view_h: f32 = 675.0`, initialized in `empty_state()` with `main_rows_new(0, 675.0, ROW_OVERSCAN)`.
   - `UiMsg.Scroll { dy: f32 }` → `scroll_rows(mut s, dy)` → `s.rows.scroll_by(dy)`; `UiMsg.RowsResize { view_h: f32 }` rebuilds the index at the new viewport height while preserving the scroll offset (wired via `sh.on_change` on the main window).
   - `draw_main` replaces `v.scroll` + 120 rows with `v.open_list("results-$start", ..., at)` + `table_rows_window(mut v, s, small, compact, at)` + `v.on_input` forwarding `ui.InputKind.Wheel { dy, .. }` to `UiMsg.Scroll { dy }` (all other input `.Pass`). Row IDs (`app-row-$idx`, `a-name-$idx`, ...), styles, icons, `UiMsg.Select` / `UiMsg.Context`, `col-head`, `status` and `results-$start` rects are unchanged.
   - `rebuild_rows(mut s)` runs inside `rebuild_order` (`UiMsg.Search`, `UiMsg.Sort`, `UiMsg.MenuAction` filter/sort changes, `UiMsg.DoRefresh`, `UiMsg.StoreTick`, `UiMsg.SelectTab`, startup `refresh_apps`) and `UiMsg.Page`, so every `page_start` / `order` change resets the index.
   - `load_icon_batch` / `icon_cursor` still map page-relative `slot` → `s.icon_ids[slot]`; `one_row` receives that same `slot` from `at.first..at.end`.
   - The pre-virtualization `v.scroll` + full-page renderer survives only as `ux_full_rows` / `ux_full_layout_draw` in the offscreen harness section, used as the geometry-parity baseline test.
2. **Enter keyboard shortcut (live)** — `src/ui/ui_main.blood` `draw_main`: `v.key(ui.KeyIn.Enter, ui.Mods {}, UiMsg.Context { row: s.selected })` guarded by `s.selected < s.apps.len()`. Equivalent to the F10/right-click context menu without triggering uninstall.
3. **Tests (8 virtualization / UX tests, all live where applicable)** — `src/ui/ui_main.blood`, `src/ui/ui.blood`:
   - `virtual row window math covers viewport with overscan and clamps`
   - `live draw_main realizes windowed geometry identical to full layout at 588 and 1200 pt` (scroll offsets 0 / 270 / 900 / 2700 pt; exact `col-head`, `status`, `results-0`, every realized row and `a-name-$r` rect; exact node counts)
   - `virtualized list preserves selection and batch selection styling`
   - `native wheel scrolling updates live virtual rows with exact geometry parity` (3 consecutive wheel events at 588 and 1200 pt through `Scene.input_with` → `UiMsg.Scroll` → `s.rows` → `draw_main`)
   - `row index rebuilds on search, sort, filter, page and refresh`
   - `menu open and close cause zero layout shift in live virtual draw_main` (scrolled list, 588 and 1200 pt)
   - `Enter opens context menu only when a row is selected`
   - `selection and batch-pick state do not shift row or cell geometry`

## 4. Measured before / after (offscreen `ui.Scene`, 825 pt height, 120 apps)

| Width | Scroll offset | Full layout rows / nodes | Live virtual rows / nodes | Reduction | Geometry parity |
| ---: | ---: | ---: | ---: | ---: | --- |
| 588 pt | 0 pt | 120 / 1110 | 27 / 273 | 75.4% nodes | exact (`col-head`, `status`, `results-0`, all 27 rows + `a-name`) |
| 588 pt | 270 / 900 / 2700 pt | 120 / 1110 | 31 / 309 | 72.2% nodes | exact |
| 1200 pt | 0 pt | 120 / 1594 | 27 / 385 | 75.8% nodes | exact |
| 1200 pt | 270 / 900 / 2700 pt | 120 / 1594 | 31 / 437 | 72.6% nodes | exact |

Baseline rects (unchanged): `col-head` y=87 h=26, `status` y=789 h=36, `results-0` y=114 h=675, `app-row-0` y=114 h=30, `app-row-19` y=684 h=30, `app-row-20` y=714 h=30 at both 588 and 1200 pt.

Historical verification (sequential, temporary workspace): `blood check --db ...` → `ok: check`; `blood test --db ...` → `ok listed=0 picked=90 executed=90 passed=90 failed=0 skipped=0 refused=0` (82 pre-existing + 8 virtualization/UX tests); `blood build -o ...\bleep-cli.exe --db ...` → exit 0. No GUI window was launched.

An experimental row-level `v.begin_memo_prefixed` (`x:Phase` equivalent) was also measured and **reverted**: it added MemoBook capture allocations (4480 vs 501 cumulative before warm frame) without reducing declared/laid-out nodes (1110 / 1594 unchanged), so it was not a win.

## 5. Deliberately rejected

| Practice | Reason |
| --- | --- |
| 44×44 pt / 48×48 dp touch targets (`touch-target-size`, `touch-spacing`) | `pro-rules.md` scope notice: mobile/touch only. Desktop mouse/keyboard app; 30 pt row and 26 pt header controls match Geek/Revo density and the owner's compact-dropdown constraint. |
| Generic skill palettes / design-system generation (`--design-system`) | The canonical 16-token Bleep palette is SSOT and passes WCAG ≥4.5:1 for all text pairs; generic palettes would violate it. |
| Fluent Mica/Acrylic, rounded cards, ContentDialog (`stack winui` Styling / Controls) | Speed promise and no AI slop / big gradients; `src/ui/ui.blood` uses flat VOID/TILE/PANEL surfaces and a 196×296 pt floating dropdown that must not change. |
| Animations, GSAP presets, spring transitions (`reduced-motion`, `spring-physics`) | No decorative motion in `draw_main`; speed promise and 60 fps budget favor instant feedback. |
| Changing column widths, disabled button contrast, status bar, native chrome | Exact-appearance requirement; audit found no defect requiring changes there. `src/ui/ui.blood` was changed only to carry the virtual list state, scroll/resize messages and index rebuilds. |
| Rewriting `status_bar` 7 pt gap to 8 pt (`8dp spacing rhythm`) | Would shift `stats` text rect inside `status` for a 1 pt cosmetic gain; parity requirement wins. |
| Up/Down arrow selection without scroll-into-view | Not requested; deferred as a separate keyboard-navigation feature. |
