# Ntream iOS-Style UI Redesign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Give Ntream a cohesive, mature iOS-style look — consistent design tokens, a compact icon-first sidebar, a clean browse board, and polished detail/list pages — while fixing the latent sidebar geometry inconsistency.

**Architecture:** Establish a single design-token layer in `theme.hpp` (radii, spacing, sidebar geometry) and make every surface draw from it instead of magic numbers. Redesign each surface (sidebar, browse, detail, cloud, downloads) in dependency order, keeping the existing `SearchUi` drawing primitives. Verification is: the existing host framebuffer/FreeType harness (`C:/Users/Jambo/AppData/Local/Temp/uihost/`), CI host-tests (`tests/*.py`, `check_native_ui.py`), and on-device screenshots pulled over FTP.

**Tech Stack:** C++17, libnx, FreeType, the in-repo `SearchUi` software renderer, Phosphor icon bitmaps (`app/source/icons.hpp`).

**Spec:** This document is the spec (no separate design doc). Prior UI history lives in `docs/HANDOFF.md`.

## Global Constraints

- Never touch system web applet APIs; `tests/check_native_ui.py` must keep passing.
- Version string is bumped each delivery: `Makefile` nacptool, `.github/workflows/build.yml` artifact name, `app/source/main.cpp` `Version`, and `core/source/{http,cloud,cloud_auth,download}.cpp` User-Agents must all be updated to the same `x.y.z` (next: `0.2.0`).
- All changes go straight to `main`; commit titles end with `in vX.Y.Z`.
- No real share URLs, passwords, tokens, or captchas in code/logs/fixtures.
- Deploy to device `192.168.1.171:5000` (SD:/switch/Ntream/Ntream.nro); the app must be closed before deploy or the NRO rename fails with `553 busy`.
- CI Actions must be `build` + `host-tests` both `success`; report real run IDs, SHA, artifact ZIP/NRO hashes.

## Review Focus

These are the inputs/failure modes most likely to bite after the redesign; each is pinned to a task below.

1. **Collapse-toggle geometry jump** — toggling the sidebar must not change the expanded width; both paths must use the same `sidebarExpandedWidth`. → Task 1.
2. **Sidebar text overflow at the new width** — every label/icon in the rail must fit inside `sidebarWidth` with ≥8px gutter. → Task 2.
3. **Light mode legibility** — text and icons must stay readable on the light palette (no "icon same color as capsule" regressions). → Task 2/4.
4. **Board card focus ring clipping** — the focus accent ring must not overlap the next card or the screen edge when gutters shrink. → Task 3.
5. **Gallery counter overlapping the blurred hero** — the screenshot counter and arrows must stay inside their panel at every scroll position. → Task 4.

---

## File Structure

- **`app/source/theme.hpp`** — design tokens: radii, spacing, sidebar geometry, palette (light/dark). Single source of truth.
- **`app/source/ui.hpp` / `ui.cpp`** — `SearchUi` primitives + `drawSidebar`/`hintRow`; add `coverContained` (letterbox) helper for metadata-safe image wells.
- **`app/source/main.cpp`** — browse top bar + board grid, detail page, search mode, share dialogs.
- **`app/source/cloud_ui.hpp`** — 网盘 list page.
- **`app/source/download_ui.hpp`** — 下载任务/task page + task detail popup.
- **`app/source/icons.hpp`** — Phosphor bitmaps (unchanged unless an icon is missing).

---

### Task 1: Design tokens + sidebar geometry unification

**Files:**
- Modify: `app/source/theme.hpp` (radii, spacing, geometry)
- Modify: `app/source/ui.cpp` (make `drawSidebar` consume the tokens)

**Interfaces:**
- Produces: `ntream::theme::sidebarExpandedWidth` (int), `ntream::theme::sidebarRailWidth` (int), `ntream::theme::radiusCard/radiusSmall/radiusPill`, `ntream::theme::gutter`, `ntream::theme::pad`; `applySidebarLayout(bool)` now uses `sidebarExpandedWidth` for the expanded case (bug fix).

- [ ] **Step 1: Fix the geometry single-source-of-truth**

In `theme.hpp`: add `inline constexpr int sidebarExpandedWidth = 176;` and change `applySidebarLayout` body to `sidebarWidth = collapsed ? sidebarRailWidth : sidebarExpandedWidth;`. Delete the stale `inline int sidebarWidth = 170;` initializer (keep `sidebarRailWidth = 68`). Keep `contentX = sidebarWidth + 12; contentW = contentRight - contentX;`.

- [ ] **Step 2: Add radius + spacing tokens**

Add to `theme.hpp`: `inline constexpr int radiusCard = 16;`, `radiusSmall = 10;`, `radiusPill = 999;` (fully-round pill), `radiusMedium = 12;`, `inline constexpr int pad = 16;`, `inline constexpr int gutter = 12;`. Replace the old `radiusCard = 14 / radiusPill = 18 / radiusSmall = 8` values.

- [ ] **Step 3: Build host harness to verify tokens compile**

Run: `g++ -std=c++17 -g -O0 -Iapp/source -Icore/include -Ithird_party -I/tmp/uihost/inc /tmp/uihost/inc/ftstub.cpp /tmp/uihost/main.cpp app/source/ui.cpp -o /tmp/uihost/test.exe`
Expected: compiles with 0 errors (radiusPill 999 is still a valid int; `roundRect` must handle radius > h/2 by clamping — see Step 4).

- [ ] **Step 4: Clamp pill radius in `roundRect`**

In `ui.cpp` `roundRect`, clamp `radius = std::min(radius, std::min(width, height)/2)` at function entry so `radiusPill = 999` renders as a full capsule. Verify the host harness still exits 0.

- [ ] **Step 5: Commit**

```bash
git add app/source/theme.hpp app/source/ui.cpp
git commit -m "Add design tokens and fix sidebar geometry source of truth in v0.2.0"
```

---

### Task 2: Sidebar redesign (compact icon-first rail)

**Files:**
- Modify: `app/source/ui.cpp` (`drawSidebar`, `hintRow`)

**Interfaces:**
- Consumes: `sidebarExpandedWidth`, `sidebarRailWidth`, `radiusCard/radiusPill`, `pad`, `gutter` from Task 1.
- Produces: no new public signatures; `drawSidebar(int activeIndex, const std::string& version, const char* const* hints, std::size_t hintCount)` keeps its signature but all internal coordinates become `w`-relative.

- [ ] **Step 1: Rewrite `drawSidebar` with `w = ntream::theme::sidebarWidth` and no magic numbers**

Header: rounded-square app mark (40×40, `radiusSmall`) at `x=pad`, title "Ntream" at `x=pad+48` size 26, subtitle `v{version} · Switch` size 13 `textTertiary` beneath. Nav items: 3 rows starting `y=140`, row height 56, active state = `roundRect(pad-4, y, w-2*pad+8, 48, radiusPill, accent, 48)` + 4px accent bar, icon 24px at `x=pad+8`, label size 20 at `x=pad+44`, `maxWidth = w-pad-44-8`. Collapsed mode: rail `w=sidebarRailWidth`, icon 30px centered at `(w-30)/2`, active pill `w-12`.

- [ ] **Step 2: Group hints into a single card above the exit row**

Draw a `roundRect(pad, hintTop, w-2*pad, hintCount*32+16, radiusCard, card)` where `hintTop = 720 - 56 - (hintCount*32+16) - 8`; render each `hintRow(pad+8, hintTop+8+i*32, hints[i])`. Ensure the exit row (below) is `roundRect(pad, 720-52, w-2*pad, 44, radiusCard, card)` with power icon (kind 23) + "退出" label, and never overlaps the hint card.

- [ ] **Step 3: Collapse chevron affordance**

In expanded mode draw a chevron glyph (reuse `icon` kind 14 `archive`? no — use `caretdown`/`caretleft` shape) at the bottom-left above exit; in collapsed mode draw the expand caret. The touch target for collapse (StickL + logo tap in `main.cpp`) stays unchanged.

- [ ] **Step 4: Verify via host harness (expanded + collapsed + hints)**

Run the harness command from Task 1. Expected: `collapsed+expanded variants OK`, exit 0. Manually confirm no coordinate exceeds `w`.

- [ ] **Step 5: Commit**

```bash
git add app/source/ui.cpp
git commit -m "Redesign sidebar as width-relative iOS rail in v0.2.0"
```

---

### Task 3: Browse page — top bar + board grid

**Files:**
- Modify: `app/source/main.cpp` (top-bar draw + touch, board grid draw + touch)

**Interfaces:**
- Consumes: `radiusPill/radiusCard/radiusSmall`, `gutter`, `pad`, `sidebarExpandedWidth` (contentX already derived).
- Produces: `browseGridX()`, `browseCellW()`/`browseCellH()` stay; values change to use `gutter`.

- [ ] **Step 1: Board geometry uses the gutter token**

Set `kBrowseSidePad = gutter/2` (6px) and `kBrowseGap = gutter` (12px); `browseGridX() = contentX + kBrowseSidePad`; `browseCellW()` already derives from `contentW`. Result: 5 columns, cards with a consistent 6px outer gutter and 12px inter-card gap, no hard zero margins.

- [ ] **Step 2: Top bar — 44px pill row**

Source pills: selected width `max(nameWidth+32, 120)` measured via a new `ui.measure`/`labelWidth` path (or fixed `activeW=176` fallback if measurement is too invasive), unselected `compactW=88`; gap 8; all pills height 40. Search / 筛选 / 页码 as 40px pills: search = icon+label 96, 筛选 = icon+label 96, 页码 = "第 N 页 / M" width 150 right-anchored at `1244-150` (no change to existing cumulative layout logic, only width constants).

- [ ] **Step 3: Board cards — cover + title + subtitle with radiusCard**

Card: `roundRect(x,y,cellW,cellH,radiusCard,cardBorder)` outer, inner `card` fill; `coverCropped` (not stretch) for the cover well `coverW=cellW, coverH=cellH-40`; title size 17 at `y+coverH+8`, subtitle (source/version) size 13 `textSecondary` at `y+coverH+26`. Focus: 3px accent ring inset 2px, `radiusCard`.

- [ ] **Step 4: Update board + top-bar touch hit-testing to match new constants**

Any `x >= contentX`/`1244`/pitch bounds in the touch chain must reference `browseGridX()` and the new pill cumulative widths (reuse the existing cumulative-width loop; only the width constants change).

- [ ] **Step 5: Verify — host harness + CI host-tests**

Run harness (compile) and `python3 tests/check_native_ui.py` locally if available; else rely on CI. Push and confirm Actions `build` + `host-tests` success.

- [ ] **Step 6: Commit**

```bash
git add app/source/main.cpp
git commit -m "iOS board grid and 44px top bar in v0.2.0"
```

---

### Task 4: Detail page polish

**Files:**
- Modify: `app/source/main.cpp` (detail draw block)
- Modify: `app/source/ui.cpp` (add `coverContained`)

**Interfaces:**
- Consumes: `radiusCard/radiusSmall`, `gutter`, tokens from Task 1.
- Produces: `coverContained(x,y,w,h,radius,cover)` — letterbox fit (bars show `imageAlpha`), used for the hero cover so non-16:9 covers aren't cropped.

- [ ] **Step 1: Add `coverContained` to `ui.hpp`/`ui.cpp`**

Signature `void coverContained(int x,int y,int width,int height,int radius,const Cover& cover);`. Fill the well with `imageAlpha`, then draw the source scaled to fit (preserve aspect, center, no crop). Rounded corners same as `coverRounded`.

- [ ] **Step 2: Hero header — title + metadata on one line, source left-aligned**

Keep the existing single-line title (`filename` at 30px) + `detailSubtitle` (19px, `textSecondary`) laid out after the title with `labelWidth`; ensure the subtitle is left-aligned immediately after the title, not right-pinned.

- [ ] **Step 3: Gallery block**

Screenshots: 3 thumbs `thumbW=272` centered in panel (keep), `coverCropped` for thumbs, counter inside panel top-right, arrows vertically centered at `y+112`. No change to logic unless it violates Review Focus #5.

- [ ] **Step 4: Resources / intro sections**

Resources rows: 56px height, `radiusSmall` pills for 转存/详情 buttons (existing); intro cards `radiusCard` with 16px internal padding. Replace stray `radiusSmall` on large cards with `radiusCard` for consistency.

- [ ] **Step 5: Verify — host harness compile; screenshot check on device after deploy**

- [ ] **Step 6: Commit**

```bash
git add app/source/main.cpp app/source/ui.cpp app/source/ui.hpp
git commit -m "Polish detail page with contained hero and consistent radii in v0.2.0"
```

---

### Task 5: 网盘 (cloud) page redesign

**Files:**
- Modify: `app/source/cloud_ui.hpp`

**Interfaces:**
- Consumes: `radiusCard/radiusSmall/radiusPill`, `pad`, `gutter`, `contentX/contentW`.

- [ ] **Step 1: Header + breadcrumb**

Header: title "我的网盘 / 夸克" 26px at `contentX+pad`, status line 15px `textSecondary`; breadcrumb as a `radiusSmall` chip row; keep the "文件操作/扫码登录" pill right-aligned.

- [ ] **Step 2: List rows**

Row height 60, `radiusSmall`, icon 28px at `contentX+16`, name 19px, size right-aligned 17px `textSecondary`; selected row `focus` fill + 4px accent bar; separators via `separator` only between rows (not a full-width line).

- [ ] **Step 3: Bottom info bar**

Keep the existing info bar (selected count + key hints) but restyle: `radiusCard` card, 4px accent bar, consistent 52px height.

- [ ] **Step 4: Verify + commit**

Harness compile (cloud_ui.hpp is included by download_ui.hpp — compile `download_ui.hpp` too if the stub set allows; else rely on CI Switch build). Commit:
```bash
git add app/source/cloud_ui.hpp
git commit -m "Redesign cloud page list and header in v0.2.0"
```

---

### Task 6: Downloads page + modals polish

**Files:**
- Modify: `app/source/download_ui.hpp`

**Interfaces:**
- Consumes: tokens from Task 1; `drawSidebar` from Task 2.

- [ ] **Step 1: Task list rows**

Group headers as `radiusSmall` chips with icon + game name; child rows 60px with progress bar `track`/`accent`, ETA/percent text, consistent 16px left padding; selected row `focus` fill.

- [ ] **Step 2: Task detail popup + filter popover + share dialog**

Restyle these overlays to `radiusCard` + `panelAlpha`, consistent 12px padding, `radiusPill` primary buttons, `radiusSmall` secondary. No behavior changes.

- [ ] **Step 3: Verify + commit**

Harness/CI. Commit:
```bash
git add app/source/download_ui.hpp
git commit -m "Polish downloads page and modals in v0.2.0"
```

---

### Task 7: Final verification + deploy

**Files:** none (docs + version already bumped)

- [ ] **Step 1: Full CI pass**

Push all; confirm Actions run with `build` + `host-tests` both `success`; record run ID, commit SHA, artifact ID, ZIP and NRO SHA-256.

- [ ] **Step 2: Deploy to device**

Close the running app, then upload via the Node deploy script (`C:/Users/Jambo/AppData/Local/Temp/ntreamXXX/deploy.js` pattern): upload `.new` → readback hash → backup `Ntream-before-v0.2.0.nro` → rename into place → verify final readback + embedded `Ntream/0.2.0`.

- [ ] **Step 3: On-device screenshot capture + pull**

Ask the user to capture screenshots of 游戏源 board, detail, 网盘, 下载任务, and the collapsed sidebar; pull `album_sd:/YYYY/MM/DD/` over FTP and inspect for any overflow/clipping/legibility issues; iterate with a follow-up commit if needed.

- [ ] **Step 4: Record in `docs/HANDOFF.md`**

Append a `## v0.2.0 iOS 风格重设计` section: tokens added, per-page changes, the geometry bug fix, CI/deploy facts, and any open follow-ups.

---

## Self-Review

**Spec coverage:** Tasks 1–6 cover tokens/geometry, sidebar, browse, detail, cloud, downloads/modals; Task 7 covers CI, deploy, and device verification. The latent `applySidebarLayout` bug is Task 1 Step 1. Light-mode legibility is Task 2/4 (Review Focus #3). Gallery counter clipping is Task 4 (Review Focus #5).

**Step scan:** Each step names exact constants, signatures, and verification commands; bodies are left to the implementer where the design tokens already determine them.

**Type consistency:** `coverContained`/`coverCropped`/`coverRounded` signatures are consistent across Tasks 3/4; `sidebarExpandedWidth`/`sidebarRailWidth` defined once in Task 1 and consumed by name later.

**Review Focus:** All five lines have an owning task (1→Task1, 2→Task2, 3→Task2/4, 4→Task3, 5→Task4).

**Proportion:** The plan is shorter than the surface it spans because the redesign is mostly token replacement + coordinate restyling on an existing renderer, not new algorithms.
