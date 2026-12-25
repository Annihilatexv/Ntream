# Detail Page Layout Optimization Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Rebuild the 游戏详情页 layout so the hero block, resources, screenshot gallery, and introduction form a clean, balanced iOS card stack with no overlap, misalignment, or wasted space.

**Architecture:** Keep the existing `SearchUi` software renderer and detail data flow (`detailData`, `detailScroll`, `detailMaxScroll`, `linkRowHits`, `galleryTop`). Replace the detail draw block's magic numbers with a single derived `y` cursor and token-driven card layouts, and align every scroll/touch hit-test constant (`top`, `bottom`, `galleryTop`) with the new drawing coordinates.

**Tech Stack:** C++17, libnx, the in-repo `SearchUi` renderer (`coverContained`, `coverCropped`, `textWidth`), design tokens in `theme.hpp`.

**Spec:** This document is the spec; it fixes the concrete defects listed under "Current Defects".

## Current Defects (verified against `app/source/main.cpp`)

1. **Duplicate arrow icons**: the gallery draws the left/right arrows TWICE at different y positions (`y+112` and `y+106` for left; `y+112` and `y+106` for right) — visibly double-ghosted arrows.
2. **Thumb focus border mispositioned**: `if(i==0) ui.rect(xx-2,y+43,thumbW+4,160,accent)` draws a SOLID filled accent rectangle *before* `drawImage` (which overpaints it), leaving only a stray offset border — and it always highlights `i==0` instead of `screenshotIndex%show`.
3. **Hero cover well mismatch**: cover is `drawImage(...,300,160, contain=true)` letterboxed inside a 160px well while `heroH` is driven by resource count (`64+quickRows*62` = 180..428) — with many resources `heroH` is 428px tall while the cover stays 160px floating at the top-left with empty space below it.
4. **Resource rows misaligned**: each row is 56px tall with 6px pitch, text at `ry+8` and URL at `ry+32`; the 转存/详情 pill is at `ry+13` — row height 56 vs text baseline 48+16=64 (text can touch bottom edge); 转存 label uses `x=rx+rw-100` with `alignRight` width 80, while pill is at `rx+rw-92` width 80 (fine), but row top border touches `ry` with 6px gap (`ry+=62`) — uneven rhythm.
5. **Header bar y**: detail top bar sits at y=16..108 (`blendRect(…,16,…,92)` + separator at 108), while content clip `top=110`; title at `y=34` size 30 — okay, but the top area has no Breadcrumb/back affordance, and the content `bottom=712` overlaps the scrollbar? Scrollbar is fine.
6. **Touch/scroll coordinate coupling**: `galleryTop = y+34` is computed after `y+=heroH+14`, while touch handlers hardcode `galleryTop+174` / `galleryTop+190` and `detailScroll+110`/`detailScroll+712` — brittle if any block height changes.

## Global Constraints

- Direct commits to `main`; commit titles end with `in vX.Y.Z` (next version: `0.2.4`).
- Version strings in sync: `Makefile`, `.github/workflows/build.yml` (`Ntream-v0.2.4`), `app/source/main.cpp` `Version`, `core/source/{http,cloud,cloud_auth,download}.cpp` UA.
- No system web applet APIs (`tests/check_native_ui.py` stays green).
- CI `build` + `host-tests` must both be `success`; report real run ID, commit SHA, artifact ID, ZIP and NRO SHA-256.
- Deploy to `192.168.1.171:5000` (`SD:/switch/Ntream/Ntream.nro`); app must be closed before deploy (`553 busy` if open); backup previous as `Ntream-before-v0.2.4.nro` (or next free backup name).

---

## File Structure

- **`app/source/main.cpp`** — detail draw block (lines ~1650–1785) and detail touch hit-test constants (lines ~988, 1005, 1186).
- **`app/source/ui.cpp` / `ui.hpp`** — no new primitives needed (`coverContained`, `coverCropped`, `textWidth` all exist); only if we add a `pill` helper (not needed).

---

### Task 1: Detail page layout rebuild (hero, resources, gallery, intro)

**Files:**
- Modify: `app/source/main.cpp` (detail draw block + touch constants)

**Interfaces:**
- Produces (module-local, for later steps in the same block): `top` = 116, `bottom` = `ntream::theme::contentRight` (only for right edge; `bottom` vertical stays 712), `w = ntream::theme::contentW - 12`, `x = ntream::theme::contentX + 6`, `rowH = 56`, `rowGap = 8`, `heroPad = 14`.
- Produces: `galleryTop` set to the gallery PANEL's top edge (`y+36` position) so touch tests use `galleryTop .. galleryTop+174` consistently with drawing.

- [ ] **Step 1: Hero block with cover proportioned to block height**

Compute resource area first: `resTitleH=32`, `maxQuick=4`, `rowH=56`, `rowGap=8`. Resource rows block height `resRowsH = quickRows>0 ? (quickRows*rowH + (quickRows-1)*rowGap) : 56`. If `accountAvailable`, reserve `accountH = 44` (`40` button + `4` gap). `heroH = std::max(212, heroPad*2 + resTitleH + resRowsH + (accountAvailable?accountH:0))`. Draw card `roundRect(x,y,w,heroH,radiusCard,panel)`.

Left column (cover well): well width `cw=300`, well height `ch = heroH - 2*heroPad` (min 184, grow with heroH so cover fills the left column cleanly). Draw cover with `coverContained(x+heroPad, y+heroPad, cw, ch, radiusSmall, cover)` (letterbox, whole cover, centered) — and remove the outer `roundRect` well double-draw by drawing a clean `imagePanel` well once.

Right column: `rx = x + heroPad + cw + 16`, `rw = w - (rx - x) - heroPad`. Section title "游戏资源" size 20 at `rx, y+heroPad`; status `filename` at `rx+96, y+heroPad+2` width `rw-96`, size 15, `muted`. Rows start `ry = y + heroPad + resTitleH` with `ry += rowH + rowGap`.

- [ ] **Step 2: Resource rows — even 56px rhythm, right-aligned pills**

Each row: `roundRect(rx,ry,rw,rowH,radiusSmall,cardElevated)`; label `text(rx+14,ry+7,link.label,16,white,rw-120)` (single line, filename-shortened not needed for label); URL `filename(rx+14,ry+29,link.url,14,muted,rw-120)`; pill `px=rx+rw-96`, `pw=84`, `py=ry+12`, `ph=32`: pill `roundRect(px,py,pw,ph,radiusPill, accent,42)` for 转存 (`mint` text) or `card` (`muted` text) for 详情, text centered: `ui.text(px, py+7, label, 16, color, pw, true)`? Keep `ui.text(px, py+7, label, 16, color, pw-16, true)` with `x=px+8` right-aligned inside padding: `ui.text(px+8, py+7, label, 16, color, pw-16, true)`. `linkRowHits.push_back({ry, ry+rowH, shareIndex})` (keep exact link bounds).

Diagnostic mode keeps `diagnosticLines` rendering inside the same `resRowsH` area (no special height overflow). Account login button (when `accountAvailable`) at `ay = y + heroH - heroPad - 40`, height 40, `radiusPill`, `accountButtonTop = ay` (touch already checks `ay`..`ay+44`).

- [ ] **Step 3: Gallery block — remove double arrows, real focus ring, clean thumb sizing**

Advance `y += heroH + 16`. Section header: "游戏截图" 22px at `x+12, y+4`; panel top `py = y + 36`, panel height `ph = 184`, `galleryTop = py` (used by touch). Panel `roundRect(x,py,w,ph,radiusCard,panel)`. Counter `text(x+w-86, py+10, (screenshotIndex+1)+" / "+n, 16, accent, 74)` inside top-right of panel (above thumbs? thumbs start `py+22`).

Thumbs: `thumbW = 280`, `thumbH = 156` (16:9 ≈ 278×156), gap `14`, `stripW = 3*thumbW + 2*gap = 868`; `startX = x + (w - stripW)/2`; thumb top `ty = py + 20`. For `i` in `[0, show)`: `xx = startX + i*(thumbW+gap)`; draw well via `drawImage(xx, ty, thumbW, thumbH, url)` (uses `coverCropped`, 16:9-16:9 no distortion); then draw border `ui.roundRect(xx-2, ty-2, thumbW+4, thumbH+4, radiusSmall+2, i==0 ? accent : cardBorder)` as an OUTLINE (draw accent border then inner well over it: draw border rect first, then image at `xx+2, ty+2` inset by 2px — simplest: draw `roundRect(xx-2,ty-2,thumbW+4,thumbH+4,radiusSmall+2, accent)` for current index and draw image at `xx,ty` → 2px accent frame).
Selection: highlight `const std::size_t cur = screenshotIndex % std::max<std::size_t>(show,1);` and draw the accent frame around index `cur` (not hardcoded `i==0`).

Arrows: single pair, vertically centered with the thumb strip: icon y = `ty + thumbH/2 - 11`, left icon at `x+14` (`ui.icon(x+14, iconY, 22, 21, accent)`), right icon at `x+w-36` (`ui.icon(x+w-36, iconY, 22, 22, accent)`). Remove the duplicate `ui.icon` calls.

Empty gallery branch: panel `roundRect(x,py,w,ph,radiusCard,panel)` at the SAME `py`/`ph` (currently `y+30` misaligned with `y+36`), placeholder text centered vertically at `py+ph/2-11`.

Advance `y = py + ph + 20`.

- [ ] **Step 4: Intro block + total scroll height**

Section title "游戏介绍" 22px at `x+12, y+2`, then `y += 36`, card `roundRect(x,y,w,introH,radiusCard,panel)` with lines at `y+10 + i*29` size 20 `white` width `w-28`. `introH = intro.size()*29 + 20`.

Compute `total` from the same cursor math instead of hardcoded sums: since `y` is advanced sequentially, record `contentTopY` before drawing (`const int startY = y;`) and compute `total = (y_after_intro - startY) + 16` (before advancing y past intro card: `total = (y + introH) - (top - detailScroll)`? Careful: `y` is already offset by `-detailScroll` when drawing). Compute `total` BEFORE applying `detailScroll`: derive from pure heights:
`totalH = heroH + 16 + (36 + 184 + 20) + 36 + introH + 16`; `detailMaxScroll = std::max(0, totalH - (bottom - top))` where `bottom=712, top=116`. Then advance draw `y` sequentially with the exact same constants (`heroH`, `+16`, panel `py=y+36` `ph=184`, `+20`, `y+=36`, intro card `introH`). Verify these two expressions agree (assert-equivalent in code review).

- [ ] **Step 5: Align touch hit-tests with new panel geometry**

- `top=116` (touch lines checking `detailTouchY>=110` / `<650` / `detailScroll+110` / `detailScroll+650` → change `110` to `top` variable where in scope, or literal `116`; check lines ~988, ~1186).
- Touch swipe on screenshots (line ~995: `detailTouchY>=galleryTop && detailTouchY<galleryTop+190`) → change `190` to `galleryTop + 184` (`galleryTop` now equals panel top `py`).
- `galleryVisible` check for A-button screenshot viewer (~line 1186): `galleryTop+174 > detailScroll+110` → use `galleryTop+184 > detailScroll+116` (and drop `detailScroll+` double-offset bug: `galleryTop` already includes `-detailScroll` in current code? Check: current code sets `galleryTop = y+34` AFTER `int y = top - detailScroll`, so `galleryTop` ALREADY includes `-detailScroll`. Keep that behavior: set `galleryTop = py` where `py` already includes `-detailScroll`, and use comparisons directly against screen coords `top`/`bottom` (not `detailScroll+top`).)

- [ ] **Step 6: Verify — host harness compile + CI**

Compile `ui.cpp` via the host harness (`g++ ... /tmp/uihost/inc/ftstub.cpp ... -o /tmp/uihost/test.exe`) to catch signature issues, and run native-UI check via node regex (`tests/check_native_ui.py` equivalent). Push and confirm Actions `build` + `host-tests` both `success`.

- [ ] **Step 7: Commit**

```bash
git add app/source/main.cpp
git commit -m "Rebuild detail page layout with proportional hero and clean gallery in v0.2.4"
```

---

### Task 2: Version bump, CI verification, deploy, screenshot check

**Files:**
- Modify: `Makefile`, `.github/workflows/build.yml`, `app/source/main.cpp` (Version), `core/source/{http,cloud,cloud_auth,download}.cpp` UAs, `README.md`, `docs/HANDOFF.md`

- [ ] **Step 1: Bump 0.2.3 → 0.2.4 everywhere**

Use `sed -i 's/0\.2\.3/0.2.4/g'` on the 7 files; verify `grep -n 0.2.4` shows Makefile, workflow artifact name, main.cpp Version, UAs.

- [ ] **Step 2: Push and confirm Actions `build` + `host-tests` success**

Poll via API with the MCP PAT; record run number, run ID, commit SHA.

- [ ] **Step 3: Download artifact, verify checksums.sha256 and embedded version**

Download ZIP with node `fetch` + PAT to `C:/Users/Jambo/AppData/Local/Temp/Ntream-v0.2.4.zip`, unzip, compare `sha256sum Ntream.nro` to `checksums.sha256`, `grep -aFoc 'Ntream/0.2.4'`.

- [ ] **Step 4: Deploy to Switch over FTP**

Copy the proven Node deploy script (`C:/Users/Jambo/AppData/Local/Temp/ntream203/deploy.js` pattern), change LOCAL path to `.../ntream204/Ntream.nro` and backup to `Ntream-before-v0.2.4.nro`. Run. If `553 busy`, ask the user to close the app (do not loop). If `Cannot read properties of null (reading '1')` on PASV, clean `DELE /switch/Ntream/Ntream.nro.new` via a small FTP client and retry. Verify on-device NRO sha256 and `Ntream/0.2.4` string via RETR.

- [ ] **Step 5: Update docs/HANDOFF.md and record in memory**

Add CI/deploy facts, version string, hashes to HANDOFF v0.2.4 entry; commit and push; save a memory note.

---

## Self-Review

**Spec coverage:** Defect 1 (double arrows) → Task 1 Step 3 (single pair). Defect 2 (focus border) → Step 3 (`cur` frame drawn as outline before image). Defect 3 (hero cover height) → Step 1 (`ch = heroH - 2*heroPad`). Defect 4 (row rhythm) → Step 2 (`rowH=56`, `rowGap=8`, vertical centers 7+32/29+14). Defect 6 (touch/scroll constants) → Steps 3 & 5 (`galleryTop = py` + `bottom`/`top` consistent).

**Type consistency:** `coverContained(x,y,w,h,radius,cover)` and `coverCropped(...)` match `SearchUi` public methods. `linkRowHits` elements are `{int top, int bottom; std::size_t shareIndex;}` — kept compatible.

**Proportion:** 2 tasks, each step concrete and independently checkable; no un-determined lines.
