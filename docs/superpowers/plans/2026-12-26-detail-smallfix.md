# Detail Page — Small Targeted Fixes (错位与显示修正)

> **For agentic workers:** REQUIRED SUB-SKILL: superpowers:subagent-driven-development or superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax.

**Goal:** On top of v0.2.4 (NOT a redesign), fix the specific misalignment / improper-display spots in the 游戏详情页 that are visible today.

**Architecture:** Three surgical edits in `app/source/main.cpp` (detail draw block only). No new files, no geometry refactor, no version-restructure. Each fix is independent and separately committable.

**Spec:** This document (issue list below came from reading the v0.2.4 draw block line-by-line).

## Issue Inventory (from the v0.2.4 code)

1. **Gallery highlight + counter are off** — thumbnails are drawn as `screenshots[(screenshotIndex+i)%n]` (window anchored at current slide), but the highlight is `cur = screenshotIndex % show` and the counter is `cur+1`. When `screenshotIndex >= show` (≥4 screenshots), the highlight sits on the wrong thumbnail and the counter wraps to "1 / N" while the actual slide is "4 / N". This is the clearest "错位".
2. **Hero cover is letterboxed into a wide box** — cover well is `300 × (heroH-28)` with `coverContained`; game covers are portrait (≈3:4), so a 300-wide box leaves large empty side bars (or top/bottom when few resources). The cover looks small and off-center ("不端正").
3. **Hero "游戏资源" header can collide with the status text** — title reserves only 104px; long status ("正在识别资源二维码…") runs into the title zone.
4. **Resource rows are vertically cramped** — 56px row holds a 16px label at `y+7`, a 14px URL at `y+29`, and a 32px pill at `y+12` (which nearly touches the URL baseline); the 转存/详情 pill text uses `y+7` baseline inside a 32px pill, sitting slightly high.

## Fixes (all in the detail draw block)

### Task 1: Gallery pager (highlight + counter)

- [ ] **Step 1** Replace the thumbnail window with a paged one:
  `const std::size_t base = (screenshotIndex / show) * show;` and draw `detailData.screenshots[(base+i)%n]`.
  Highlight `cur = screenshotIndex - base` (moves 0→1→2 within the page).
  Counter shows `screenshotIndex+1` (the true slide number) out of `n`.
- [ ] **Step 2** Commit: `git commit -m "Fix gallery pager highlight and counter in v0.2.5"`.

### Task 2: Hero cover — portrait, centered, contained

- [ ] **Step 1** Change the cover well to a fixed portrait box: `cw = 168`, `ch = min(heroH - 2*heroPad, 200)`; keep `drawImage(..., contain=true)`. Vertically center it inside the hero (`coverY = y + (heroH - ch)/2`) instead of top-pinned. The right column (rx) starts after the 168px well as today.
- [ ] **Step 2** Commit: `git commit -m "Make hero cover portrait and centered in v0.2.5"`.

### Task 3: Hero header + resource row spacing

- [ ] **Step 1** Put the "游戏资源" status on its own line below the title (title 20px at `ry`-top; status 15px `muted` on the next line, width `rw`, `filename`-shortened) so it can never collide with the title. Raise `rowH` 56→60 and give the pill `py = ry + (rowH-32)/2` (true vertical centering); URL 14px at `ry+31`, label 16px at `ry+7`.
- [ ] **Step 2** Commit: `git commit -m "Space out hero header and resource rows in v0.2.5"`.

### Task 4: Version bump + CI + deploy

- [ ] **Step 1** Bump `0.2.4` → `0.2.5` in `Makefile`, `.github/workflows/build.yml`, `app/source/main.cpp` (Version), `core/source/{http,cloud,cloud_auth,download}.cpp` UA.
- [ ] **Step 2** Push, confirm Actions `build` + `host-tests` success; record run ID / SHA / hashes.
- [ ] **Step 3** Download artifact, verify `checksums.sha256` + embedded `Ntream/0.2.5`.
- [ ] **Step 4** Deploy over FTP (close app first; backup `Ntream-before-v0.2.5.nro`; verify final readback + version string). Update `README.md` + `docs/HANDOFF.md`.

## Review Focus

1. **0 or 1 or ≥4 screenshots** — no division by zero; `show = min(3,n)` and `base`/`cur` guarded when `n==0`.
2. **Long status strings** — must not overlap title (fixed by separate line + `filename` shortening).
3. **Light/dark legibility** — pill/text keep theme tokens (`accent`, `mint`, `muted`), no hardcoded colors.
