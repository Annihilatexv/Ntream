# Detail Page Comprehensive Redesign Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Rebuild 游戏详情页 from the ground up into a clean, iOS-like product page: a strong hero header with cover + facts + actions, a proper screenshot gallery with thumbnails and a pager, a well-structured resource list with icons/badges and primary actions, and honest metadata diagnostics — with every touch target, focus state, and scroll coordinate derived from one geometry model.

**Architecture:** Introduce a small, pure C++ `detailLayout()` geometry helper (header-only in `app/source/detail_layout.hpp`, host-testable) that computes every card's position, height, and interactive row rects from `detailScroll` and content inputs. Both the draw code and the touch handlers consume the SAME returned struct — this eliminates the recurring class of "draw moved, touch stayed" bugs. Also add a small set of Phosphor icons needed for resource types (`link`, `cloud-arrow-up`/`cloud`, `key`, `qr-code`, `folder`, `caret-left/right`).

**Tech Stack:** C++17, libnx, `SearchUi` (`coverContained`, `coverCropped`, `textWidth`, `roundRect`, `icon`), Phosphor Icons (MIT, generated via the resvg pipeline used for v0.1.05).

**Spec:** This document is the spec; it includes the complete defect inventory from the code + screenshot review.

---

## Systemic Audit: What Is Actually Wrong on the Detail Page Today

Reviewed `app/source/main.cpp` (lines 1650–1780 draw, 980–1010 & 1200–1250 input, 120–155 QR/resource pipeline) and a real on-device screenshot (`20261225230735...jpg`, 1280×720). These are concrete, reproducible issues — not aesthetic guesses.

### A. Header / top bar
1. **No source switcher / back affordance**: pressing `L/R` changes the source (`detailSource`) but the user cannot tell which source is active other than tiny text; there is no visible segmented pill showing source index `i/N`.
2. **Title + subtitle overlap risk**: `ui.filename(titleX,34,title,30,…,620)` truncates the title to 620px, then places the subtitle after `textWidth(title)` — if `title` needed shortening (actual width < 620 cap), `textWidth(title)` exceeds the drawn width and the subtitle overlaps the end of the title or floats far away. Subtitle placement must be after the **drawn** title width (or in a second line / fixed column).
3. **Right top corner is empty**: theme toggle is drawn at `x=1214..1264` on ALL pages, and on detail nothing else is in the top-right. A source segmented control or "返回" chip belongs there.

### B. Hero card (cover + facts + resources)
4. **Cover is only 300px wide and letterboxed** into a variable-height box (`ch = heroH - 28`), so when there are 4 resources `heroH` grows to 360px and the cover sits in the middle of a tall blank rectangle (`coverContained` leaves large top/bottom bars or side bars).
5. **"游戏资源" header row is cramped**: `ui.text(rx, "游戏资源", 20)` + `filename(rx+104, quickStatus, 15)` on the same line — long status strings ("正在识别资源二维码…" or "资源 4/4 | 地址解析 2 | 图片识别 2 | 图片格式或尺寸不支持") overflow the resource area or collide with rows.
6. **Resource rows lack type icons**: all rows look identical plain text with a raw URL line. No cloud-brand / package / link icon, no visual distinction between 夸克分享 (transferable) and ordinary links.
7. **Long diagnostic text inside the card is raw debug output**: `detailDiagnostics` ("详情 HTTP 200 | html | 59530 B…") is shown inside the hero card like user-facing content. Diagnostics belong in a small muted info line at the bottom or behind a debug toggle, not in the main hero.
8. **转存 action has a discoverability problem**: tapping a resource row only opens the share menu if `linkRowHits` matched (`transferable`), otherwise tapping does NOTHING. Non-transferable rows still show a "详情" pill with no tap handler (`openShareMenu` only handles share links).

### C. Screenshot gallery
9. **Gallery is 3 fixed thumbnails + arrows with no continuous scroll**: `cur = screenshotIndex % show` highlights index 0 of the window, so the accent border ALWAYS stays on the left thumbnail (never moves across the 3 thumbnails) — feels broken when pressing ←/→. In reality `moveShot` slides the window by 1 and `cur` always becomes 0 unless wrapping.
10. **Counter `cur+1` shows the window offset**, not a proper page indicator; clicking a specific thumbnail does NOT open that screenshot (`openShareMenu`/`screenshotViewer` ignores which thumb was tapped).
11. **A button logic conflict**: pressing `A` opens the fullscreen screenshot viewer whenever `galleryVisible` (`galleryTop+184 > 116 && galleryTop < 712`) — which is almost always true — so **you cannot trigger "微信验证码登录" via A** even when an account button is on screen.

### D. Touch / hit-testing geometry
12. **`linkRowHits` uses screen-y** (`{ry, ry+rowH}` where `ry` includes `-detailScroll`), while `accountButtonTop` also uses screen-y — fine — but rows scrolled partially off-screen are still hit-testable outside the clip area (`top..bottom` clamp exists, partially OK), and `openShareMenu(row.shareIndex)` maps a `links[i]` index into `shareLinks` (a DIFFERENT filtered vector of only Quark links). If `links[0]` is not a Quark link and `links[1]` is, `shareIndex` (from `found - shareLinks.begin()`) is correct for `shareLinks`, but `linkRowHits` only pushes `transferable` rows — non-transferable rows have no click handler at all.
13. **Sidebar touch-to-back**: tapping anywhere on the sidebar (`detailTouchX < sidebarWidth`) closes the detail page (`buttons |= B`) — a user who taps the sidebar intending to switch to 网盘 gets bounced back to the game list instead.

### E. Icons
14. Detail page uses NO icons except small chevrons; resource pills ("转存"/"详情") are text-only tiny 30px-tall pills inside 56px rows. Adding Phosphor icons for cloud/link/folder/package/qr makes the page instantly look like a real product instead of text blocks.

---

## Design Target (v0.3.0)

Screen 1280×720, sidebar 176px (existing token), content area `contentX..contentRight` (`188..1268`), vertical content `top = 112` down to `bottom = 708` (12px bottom margin), scrollbar 6px at `contentRight-6` (inside the margin, never under cards).

### 1. Top bar (compact, y=14..96)
- Left: game title (size 28, `filename` shortened to fit `min(620, remainingWidth)`), **measured via the shortened display string's width** — fix overlap by computing the width of what is actually drawn.
- Right of title (if space): a muted `·` or version chip.
- Right side (x ending at `contentRight-60` to leave room for theme toggle): **source switcher pill group**: `L  源名 (i/N)  R` rendered as a compact capsule (`focus` background, mint text) with chevron icons; only when `games[selected].listings.size() > 1`.

### 2. Hero card (fixed height, no cover floating in a tall box)
Fixed height `heroH = 228`:
- **Left: cover well** `x+14, y+14`, size `180 × 200` (portrait 9:10) with `coverContained` (never squashed, fills portrait box nicely; cover image area 180×200 — actual game covers are portrait so letterbox bars are tiny).
- **Middle column (facts)**: `x = coverRight + 20`, width `factsW = 340`:
  - Game title (again, large and prominent — 24px, 2 lines if needed, or version/summary) — actually hero facts should show: **来源名称** (`listing.sourceName`, 20px accent), **版本 / 更新日期** (`game.version` / `game.updated`, 16px textSecondary), **简介摘要** (first 3 lines of `listing.summary` or `intro[0..2]`, 16px muted), and a **primary action row** at the bottom of this column.
- **Primary action row** (bottom of middle column): two big `radiusPill` buttons:
  - **转存并下载** (accent pill, icon download) — opens the first transferable Quark share (`openShareMenu(0)` or `startShareSave`); disabled/muted when `shareLinks.empty()`.
  - **原站账号** (secondary pill, icon key) — only if `accountAvailable`; else "来源详情" info.
- **Right column (资源列表 preview, width `rw ≈ 480`)**: header row "资源 · N 条" + status badge; then a fixed-height viewport of **3 compact resource rows** (rowH 48, gap 8) with icon + label + provider tag + 转存 chip. More rows visible when the user scrolls down into the dedicated **Resources section** below (no duplicate tiny list stuck in the hero).

Rethink: putting resources in BOTH hero and below duplicates them. **Better single responsibility per card**:
- **Hero card** = cover (portrait) + 游戏信息 (来源、版本、更新日期、评分/简介摘要) + 主操作按钮行 (`A 进入/预览截图`, `X 转存夸克分享`, `Y 刷新`).
- **Screenshot gallery card** = 3 thumbnails with a WORKING selection cursor (selected thumb has accent border and moves left→right; pressing A opens fullscreen viewer at `screenshotIndex`).
- **Resources card** = full resource list (all `detailData.links`, scrollable via page scroll), each row with provider icon (Quark → mint cloud icon, Baidu/other → accent link icon, package → package icon), label, host subtitle, and a right-aligned action badge (`转存` / `打开` / `下载`). All rows tappable: transferable → open share menu; non-transferable → copy/open detail? We must not use browser; non-transferable rows show a status badge ("外链") and tapping shows a toast "外部网盘链接请在电脑端打开" — honest feedback instead of silent no-op.

### 3. Geometry model (`detail_layout.hpp`)

Create `app/source/detail_layout.hpp` — pure data, no libnx drawing:
```cpp
#pragma once
#include <vector>
#include <cstddef>
namespace ntream {
struct DetailRect { int x, y, w, h; };
struct DetailRowRect { DetailRect r; std::size_t linkIndex; bool transferable; };
struct DetailLayout {
    int top = 112, bottom = 708;
    DetailRect hero;           // hero card rect (screen coords)
    DetailRect cover;          // cover well rect
    DetailRect facts;          // facts block rect
    DetailRect btnPrimary;     // 转存并下载 / 主操作
    DetailRect btnSecondary;   // 刷新/登录等次按钮
    DetailRect gallery;        // screenshot panel rect (inside it thumbs derived)
    std::vector<DetailRect> thumbs; // 3 thumb rects (screen coords)
    DetailRect resources;      // resources card rect
    std::vector<DetailRowRect> resourceRows; // visible resource rows (screen coords)
    DetailRect intro;          // intro card rect
    int totalH = 0;            // total scrollable content height (layout height)
    int maxScroll = 0;
    // Given scrollY, compute everything
};
DetailLayout computeDetailLayout(int contentX, int contentW, int detailScroll,
    std::size_t linkCount, std::size_t screenshotCount, std::size_t transferCount,
    bool accountAvailable, std::size_t introLineCount);
}
```
All interactive rects (`btnPrimary`, `btnSecondary`, `thumbs`, `resourceRows`) are returned in **screen coordinates** and clipped to `[top, bottom]`. Touch handlers iterate over this same struct — zero chance of drift.

### Global Constraints

- Commit directly to `main`; commit titles end with `in vX.Y.Z` (next version: `0.3.0`).
- Bump version in: `Makefile`, `.github/workflows/build.yml`, `app/source/main.cpp` (`Version`), `core/source/{http,cloud,cloud_auth,download}.cpp` UA strings.
- Native UI only (`check_native_ui.py` must pass); no web applet.
- New icons generated with the established Phosphor + resvg pipeline (`C:/Users/Jambo/AppData/Local/Temp/resvg` + `@phosphor-icons/core` already installed in temp; MIT notice already in `third_party/NOTICE.txt`).
- CI `build` + `host-tests` both `success`; record real run ID, SHA, artifact ID, ZIP/NRO SHA-256.
- Device `192.168.1.171:5000`; close app before deploy; backup previous NRO before replacing.

---

### Task 1: Icons + pure geometry model (`detail_layout.hpp`)

**Files:**
- Modify: `app/source/icons.hpp` (add 4 Phosphor bitmaps), `app/source/ui.cpp` (map kinds 24..27)
- Create: `app/source/detail_layout.hpp`
- Test: `tests/detail_layout_test.cpp` (pure C++, compiled & run via a small Python or Node runner — host tests run in CI Python)

**Interfaces:**
- Produces: `icon` kinds `24` = link (`icons::link`), `25` = cloud (`icons::cloud`), `26` = key (`icons::key`), `27` = qr-code (`icons::qrCode`).
- Produces: `ntream::DetailLayout` + `computeDetailLayout(...)` as specified above, plus `DetailLayout` field `int maxScroll`.

- [ ] **Step 1: Generate 4 Phosphor icons via resvg pipeline**

Write a small Node script (modeled on `gen_icons3.js` in temp) using `C:/Users/Jambo/AppData/Local/Temp/resvg/node_modules/@resvg/resvg-js` and `@phosphor-icons/core` SVGs: `fill/link-fill.svg`, `fill/cloud-fill.svg`, `fill/key-fill.svg`, `fill/qr-code-fill.svg` (check regular/ if fill missing). Append declarations before the namespace closing brace of `app/source/icons.hpp` in exact existing format (24 strings of 24 hex chars each, no commas). Verify `ui.cpp` compiles via host harness after mapping kinds 24..27 in `ui.cpp`.

- [ ] **Step 2: Write failing host test `tests/detail_layout_test.cpp` + `tests/run_detail_layout.py`**

Assertions:
- `top=112, bottom=708` for all link counts (0, 3, 10) and scroll values.
- No two interactive rects overlap when all are visible; every `resourceRows[i].r` lies within `[top, bottom]` (fully visible only).
- `thumbs.size() == min(3, screenshotCount)`; when `screenshotCount >= 3`, `thumbs` are horizontally ordered without overlap inside `gallery`.
- Scrolling (`detailScroll` increasing) shifts `resourceRows` screen-y upward by exactly `detailScroll` difference for rows that stay inside `[top, bottom]`.
- `maxScroll == max(0, totalH - (bottom-top))`.
- Negative `detailScroll` is clamped to 0 (`detailScroll` effective = 0).

Run via `c++ -std=c++17 -Wall -Wextra -Werror app/source/detail_layout.hpp tests/detail_layout_test.cpp`? Header-only is not compiled directly — test cpp includes `"detail_layout.hpp"` with `-Iapp/source`. Run: `c++ -std=c++17 -Wall -Wextra -Iapp/source tests/detail_layout_test.cpp -o /tmp/dlt && /tmp/dlt`. Expect PASS.

- [ ] **Step 3: Implement `detail_layout.hpp`**

Layout (vertical cursor `cy` starts at `top - detailScroll`):
- `hero`: height 224; cover well inside hero `(x+14, cy+14, 176, 196)`; facts block `(coverRight+18, cy+14, factsW, heroH-28)` where `factsW = w*0.46 - 60` (~490px); `btnPrimary` and `btnSecondary` sit inside facts bottom; resource preview NOT in hero.
- `cy += heroH + 14` → `gallery`: section header above panel (`gallery` rect = panel itself, height 186; `thumbs` inside with 16px padding, 3 thumbs `tw = (w - 2*80 - 2*12 - 28)/3` so arrows have clear lanes). Only `thumbs.size()` entries, clamped to fully-visible (`r.y >= top && r.y + r.h <= bottom`).
- `cy += galleryH + 14` → `resources` card: header height 38; each row height 50, gap 8 (`rowH=50`, step 58); `resourceRows` stores ALL rows' screen rects (caller filters by `[top,bottom]` overlap); rows beyond `maxVisible`? NO — store ALL linkCount rows in `resourceRows` so touch only needs to check `r.y >= top && r.y + r.h <= bottom` (partial rows can also be tappable if we check intersection with `[top,bottom]` — simpler: touch checks full containment).
- `cy += resourcesH + 14` → `intro`: title 34 + card of `introLineCount*28 + 20` height.
- `totalH = (cyEnd - (top - detailScroll)) + 14` (using un-scrolled total: compute cursor without `-detailScroll` for `totalH`, or `totalH = cyEnd - top + detailScroll + 14`).

- [ ] **Step 4: Run tests → PASS; wire into `tests/run_detail_layout.py` and `build.yml` host-tests**

Add workflow step `name: Test detail layout geometry` running `python3 tests/run_detail_layout.py`. Run harness compile for `ui.cpp` (icons 24..27). Commit:
```bash
git commit -m "Add detail layout geometry model and resource icons in v0.3.0"
```

---

### Task 2: Rebuild the detail draw block on the geometry model

**Files:**
- Modify: `app/source/main.cpp` (replace detail draw block lines ~1650–1785)

**Interfaces:**
- Consumes: `computeDetailLayout` from Task 1 (`DetailLayout` fields above), icons `1`(magnifier), `3`(download), `19`(image), `20`(filter), `24`(link), `25`(cloud), `26`(key).
- Produces: stores `detailLayoutState = computeDetailLayout(...)` in a local variable (or re-computes with identical inputs on touch — see Task 3; recompute via helper lambda `currentDetailLayout()` is cleanest and avoids stale state).

- [ ] **Step 1: Add `currentDetailLayout()` helper lambda near draw block**

Uses `detailScroll`, `detailData.links.size()`, `detailData.screenshots.size()`, `transferCount` (`shareLinks.size()`), `accountAvailable`, `intro.size()`.

- [ ] **Step 2: Draw top bar cleanly**

Title shortened to fit `maxTitleW = contentRight - contentX - 220` (reserve right side for source switcher + theme capsule); subtitle drawn at `titleX + textWidth(drawnShortenedTitle)`? `filename` shortens internally — instead compute the shortened string once via `ntream::shortenFilename` (header `filename_layout.hpp` already exists, measure via `ui.textWidth`) so we know its EXACT drawn width; place subtitle right after it. Source switcher pill at `contentRight - 64 - sw` (when `listingCount > 1`), showing `listing.sourceName` truncated + chevron icons + `i/N`.

- [ ] **Step 3: Hero card — cover + facts + action buttons**

Facts column draws:
- Line 1: source badge (`icon` kind 0 gamecontroller small + `sourceName`, 19px accent)
- Line 2: version / update (`版本 …` / `更新 …`, 15px muted; omit empty)
- Lines 3..5: summary lines (`intro[0..min(3,intro.size())]`, 16px textPrimary, `text` wraps nothing so pass individual lines)
- Bottom: two `radiusPill` buttons:
  - Primary (`btnPrimary`, accent fill when transferable): icon download (kind 3) + `转存并下载` (or `转存夸克分享` if only save) text; if no transferable link: muted card + `转存未可用`.
  - Secondary (`btnSecondary`): if `accountAvailable` → key icon (26) + `账号登录`; else refresh icon? Use Y icon kind 8? Use `刷新资源` with package icon (13).

- [ ] **Step 4: Gallery card with REAL 3-thumb cursor**

- Draw a header row above panel: "游戏截图" + `screenshotIndex+1 / n` on right.
- Draw 3 thumbs: index `k` maps to `shotIdx = (screenshotIndex + k - curOffset + n) % n`? Simpler and predictable: window start `base = (screenshotIndex / show) * show` (pages of 3) OR keep sliding window anchored at `screenshotIndex - center`. Cleanest iOS pager: `base` derived so current slide is visible and `curOffset` computed; simplest correct: window `[screenshotIndex, screenshotIndex+show)` with modulo — since user explicitly disliked the stuck highlight, highlight the **selected thumbnail directly**: draw all thumbs starting from `screenshotIndex` (`(screenshotIndex + i) % n`) and highlight thumb `i == 0`? That was the old complaint.
  → Fix by anchoring window on `galleryPage = (screenshotIndex / show)` and `curOffset = screenshotIndex % show` within that window (when `screenshotIndex` advances within a window, highlight moves across 0→1→2!). Use `base = galleryWindowBase` where `galleryWindowBase` = `screenshotIndex - (screenshotIndex % show)`; thumbs draw `shots[(base+i)%n]`, highlight thumb `curOffset`, counter shows `screenshotIndex+1 / n` (the true current slide index). Pressing ←/→ calls `moveShot` — cursor now visibly moves across the 3 thumbnails.
- Arrow icons (`21` left, `22` right) vertically centered on thumb strip, single pair, in reserved 56px side lanes.

- [ ] **Step 5: Resources card with type icons + provider badges + action chips**

Header inside card: "游戏资源" 20px + right-aligned count/status `filename` (`width` limited so it never overlaps title). Rows (only rows fully inside `[top, bottom]`):
- Row bg `cardElevated`, `radiusSmall`, height 50.
- Provider icon at `r.x+14` (kind `25` cloud for transferable Quark, kind `24` link otherwise) colored accent/mint.
- Label at `r.x+48` size 17 (width `r.w - 180`), host/URL subtitle NOT needed as second line since row is 50px — draw label on one line centered vertically (`r.y+15`), and a small muted host text next to it if space (or keep URL small below at 13px: row 50 fits label 15px at y+7 and URL 13px at y+27 cleanly — use label `r.y+6` size 15 and URL `r.y+26` size 12 `textTertiary`).
- Right chip (`84×30`, `radiusPill`, y=`r.y+10`): transferable → `转存` (accent tint, mint text + tiny cloud icon or text); non-transferable → `外链` muted card.

- [ ] **Step 6: Intro card**

`intro` rect: header "游戏介绍" above card (include in layout), card body lines size 18, `introLineH=28`, `radiusCard`. Keep `ui.clipVertical` and `ui.resetClip()` clean.

- [ ] **Step 7: Commit**

`git commit -m "Draw detail page from geometry model with icon-rich cards in v0.3.0"`

---

### Task 3: Wire touch & buttons to the SAME geometry model

**Files:**
- Modify: `app/source/main.cpp` (detail input block ~lines 980–1010 and button block ~lines 1200–1240)

**Interfaces:**
- Consumes: `currentDetailLayout()` and `ntream::DetailLayout` from Tasks 1–2.

- [ ] **Step 1: Touch on detail**

Replace `linkRowHits` loop and `galleryTop` hardcodes with:
- Recompute `const auto L = currentDetailLayout();` at touch time.
- Only handle taps that are a **clean release without drag** (`!detailDragged` — keep existing drag tracking; also apply the 10px threshold: `detailDragged` only set when `abs(dy)>10` — already so).
- Taps inside `L.btnPrimary` → if `shareLinks` non-empty `openShareMenu(0)` else `message="暂无可转存的夸克分享"`.
- Taps inside `L.btnSecondary` → `accountAvailable` ? open account login (factor out the existing `openAccountLogin()` lambda shared with A-button logic!) : `detailCache.erase(detailKey); resetDetail();` (refresh).
- Taps on thumbs `L.thumbs[i]` → set `screenshotIndex = (base + i) % n`, then `screenshotViewer = true` (tap thumbnail to view fullscreen — expected user behavior!).
- Taps on `L.resourceRows[j]` (only if row fully visible in `[L.top, L.bottom]`) → if `row.transferable` → find its matching share in `shareLinks` (match by URL via index mapping, NOT positional assumption: map `linkIndex` → URL → index in `shareLinks`) and `openShareMenu(shareIdx)`; else `message = "该资源为外部链接，请使用电脑浏览器打开"` (`dirty=true`).
- Tapping left/right arrow lanes inside `L.gallery` (outside thumbs, x near left/right panel edge) → `moveShot(-1/+1)`.
- Remove the old behavior "tap anywhere on sidebar → close detail with B" for nav rows that open 网盘/下载: since sidebar taps on browse pages already switch pages via the shared sidebar touch branch, on detail route sidebar taps through the same 3-tab nav logic (tab 0 → leave detail; tab 1 → leave detail + open cloud; tab 2 → leave detail + open downloads) instead of blanket `B`.

- [ ] **Step 2: Button A on detail**

- If `screenshot` focus / default: pressing `A` when no share modal open:
  - If account login focused? Keep deterministic and non-conflicting: `A` opens fullscreen screenshot viewer if `detailData.screenshots` non-empty (and gallery is visible OR always? Always when screenshots exist is simpler and predictable). Account login is reachable via `btnSecondary` tap and a dedicated button? Add `Z L`? Simpler: `A` = open fullscreen screenshot viewer (if screenshots) else open primary action (share / login). Account login button has a clear label. Ledger this mapping so it never silently conflicts again.

- [ ] **Step 3: Update sidebar hints for detail**

Hints: `{"X  转存分享","A  预览截图","←/→  换图","↑/↓  滚动","L/R  来源","Y  重试","B  返回"}` (7 hints — fits since hints are one-per-row and `hintY` clamps at 430; verify bottom card doesn't overlap: 7*32+16=240 → top = 720-52-8-240=420 > nav bottom (132+3*56=300) ✓).

- [ ] **Step 4: Verify + commit**

Run `tests/run_detail_layout.py` (host geometry test), `ui.cpp` harness compile, native-UI check; push and verify CI. Commit:
`git commit -m "Wire detail touch and actions to geometry model in v0.3.0"`

---

### Task 4: Version 0.3.0, CI, deploy, docs, memory

- [ ] **Step 1: Bump all `0.2.4` → `0.3.0`** in the 7 files; verify no `0.2.4` remnants in those files.
- [ ] **Step 2: Push → confirm Actions `build` + `host-tests` success** (including new `Test detail layout geometry` step). Capture run ID, SHA, artifact ID, hashes.
- [ ] **Step 3: Download & checksum-verify** NRO via `checksums.sha256`.
- [ ] **Step 4: Deploy to Switch via FTP** (close app first; backup as `Ntream-before-v0.3.0.nro`; verify final readback hash + `Ntream/0.3.0` string).
- [ ] **Step 5: Update `README.md` + `docs/HANDOFF.md`** and save memory note. Ask user to verify on device and screenshot if needed.

---

## Review Focus (input classes most likely to break)

1. **0 / 1 / 2 / 10+ resources, 0 / 1 / 2 / 7 screenshots**: layout must produce no out-of-bounds indexing (`n==0` never computes `% n`). → Task 1 tests assert `thumbs.size() == min(3, screenshotCount)` and safe indices.
2. **Long game titles & long diagnostic strings**: must never overlap subtitle or right-hand buttons. → Task 2 uses pre-shortened strings + measured widths.
3. **Scrolling with touch while rows partially visible**: partial rows never receive taps. → Task 3 checks full containment inside `[top, bottom]`.
4. **Mixed links where first link is NOT transferable**: `openShareMenu` index must map through URL lookup in `shareLinks`, not raw index. → Task 3 URL lookup mapping.
5. **Dark / Light mode legibility**: icons and chips use theme tokens (`accent`, `mint`, `muted`), never hardcoded dark-only colors.
