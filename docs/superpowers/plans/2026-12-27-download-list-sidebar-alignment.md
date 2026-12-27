# Download List Collapse and Sidebar Alignment Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 修复下载管理中游戏组折叠/展开时的状态、选择和显示错位，并将侧栏下载进度与下载管理合并为一个稳定的导航项，同时让游戏源按键提示与其它模式按键提示统一下对齐。

**Architecture:** 保留现有 `DownloadCenter` 的任务数据和 `expandedGames` 状态，但把可见下载列表的计算与选择映射明确为一个可测试的行模型：每个可见行标识组头或子任务、真实 task index、所属 group key 和是否展开。绘制、触控、按键导航和菜单定位全部使用同一行模型，避免当前 `taskSelected`、可见行索引和组头判断分别计算造成的折叠错位。侧栏只保留导航项内的下载摘要；按键提示卡固定以退出行上方为底部锚点，不再为已合并的进度摘要额外让位。

**Tech Stack:** C++17、Nintendo Switch/libnx、FreeType framebuffer UI、本地 UI harness、GitHub Actions `build` 与 `host-tests`。

**Spec:** 本计划文档；需求来自当前会话：下载中的折叠列表逻辑/显示修复；侧栏下载进度与下载管理合并；游戏源按键提示向下移动并与其它板块对齐。

## Global Constraints

- 所有修改直接提交 `main`，不创建分支或 PR。
- 不调用 Switch 系统浏览器或 Web applet。
- 侧栏没有活动或排队任务时，不显示任务数、网速或空进度占位。
- 下载目录继续固定为 `SD:/downloads/`；不得提交真实 Cookie、Token、分享地址或提取码。
- `build` 与 `host-tests` 必须均 success 后才能部署或报告完成。
- UI 必须通过现有本地主机 framebuffer/FreeType harness；不以禁用功能规避回归。

## Review Focus

- 折叠组中当前选中的是隐藏子任务时，折叠后焦点必须回到该组头，不能越界或跳到另一组；由 Task 1 的行模型/selection 测试覆盖。
- 多个组同时展开、组内有完成/运行/排队/失败混合状态时，组头计数、进度、速度和子行顺序必须一致；由 Task 1 和 UI harness 变体覆盖。
- 任务历史排序或任务完成后改变 `tasks` 顺序时，已展开组必须按稳定 `gameKey` 保留或安全清理，不得把别的组误展开；由 Task 1 的重建视图测试覆盖。
- 触摸点击最后一行、分页边界和折叠图标时，触控行必须与绘制行一一对应；由 Task 2 的输入边界测试/人工 harness 覆盖。
- 有下载任务和无下载任务两种状态下，侧栏进度摘要不能挤压或改变按键提示卡的底部位置；由 Task 3 的侧栏几何变体测试覆盖。

---

### Task 1: 建立统一的下载可见行模型并修复折叠逻辑

**Files:**
- Modify: `app/source/download_ui.hpp`（`gameExpanded`、`isGroupHeader`、`visibleTaskRows`、`selectedRow`、`menuTop`、下载页输入/绘制调用点）
- Create: `tests/download_view_test.cpp`（纯视图模型测试；若现有测试构建不便，抽取最小 helper 到 `app/source/download_view.hpp`）
- Modify: `tests/run_download_view.py` 或 `.github/workflows/build.yml`（注册 host test）

**Interfaces:**
- Produces a single view-model interface used by both input and rendering: a visible row sequence where each row has `RowKind::{GroupHeader,Task}`, `taskIndex`, `groupKey`, and `groupExpanded`/`isChild` information. Exact type may remain private to `DownloadCenter` if the host test uses a small extracted pure helper.
- `selectedRow` must return a visible-row position and must map a hidden `taskSelected` to its group header; `taskSelected` remains the canonical real task index for menus/details.

- [ ] **Step 1: Write failing view-model tests**
  - Build fixtures with two groups, including one single-task group and one multi-task group.
  - Assert a collapsed multi-task group produces exactly one group-header row; an expanded group produces one header followed by its members in task order.
  - Assert two groups can be expanded simultaneously.
  - Assert a selected child maps to the group header after that group is collapsed.
  - Assert page positions are based on visible rows, while menu/detail task indices remain real task indices.
  - Assert removing/reordering tasks does not make a stale expanded key expand a different group.

- [ ] **Step 2: Run the focused test and verify it fails for the current implementation**
  - Run: `python tests/run_download_view.py` (or the exact host-test command added for the extracted helper).
  - Expected: the new selection/stale-key or row metadata assertion fails before implementation.

- [ ] **Step 3: Implement one canonical visible-row builder**
  - Replace parallel `isGroupHeader`/`visibleTaskRows` decisions with one builder that emits group headers for groups with two or more tasks and emits child rows only when that group is expanded.
  - Keep groups in the existing task order and use `gameOf()` as the group identity.
  - Normalize `expandedGames` when rebuilding or after task removal so keys with no remaining tasks are removed; never let a stale key affect another group.
  - Make `selectedRow`, `menuTop`, pagination, draw, and input consume the same visible-row sequence. When a selected real task becomes hidden, select its group header without changing the underlying task index until the user acts on it.
  - Ensure group-header A toggles only that group, while A on a child opens that child’s action menu; B collapses all expanded groups only when no modal/menu is active.

- [ ] **Step 4: Update group/header display from the same row metadata**
  - Render group header progress from all members, including active, waiting, paused, failed, cancelled and completed states without treating a zero-total history item as active transfer.
  - Render child indentation, connector, status and progress only for child rows; no child styling or stale child text may remain after collapse.
  - Keep current multi-group expansion and ensure each expanded group’s arrow, subtitle, task count, aggregate rate and percentage correspond to the exact group key.

- [ ] **Step 5: Run focused tests and UI harness**
  - Run the download view test and the existing UI harness (`python tests/check_native_ui.py` or the repository’s documented command).
  - Expected: all focused assertions pass, and collapsed/expanded/multiple-group framebuffer variants pass.

- [ ] **Step 6: Commit**
  ```bash
  git add app/source/download_ui.hpp app/source/download_view.hpp tests/download_view_test.cpp tests/run_download_view.py .github/workflows/build.yml
  git commit -m "Fix download group row model and collapse selection"
  ```

### Task 2: Make download input, pagination, and menu hit testing use visible rows

**Files:**
- Modify: `app/source/download_ui.hpp` (download-page `input`, row selection, touch mapping, action/menu entry points)
- Test: `tests/download_view_test.cpp` and UI harness variants

**Interfaces:**
- Consumes Task 1’s canonical visible-row sequence and visible-position/real-task-index mapping.
- Produces consistent behavior for keyboard, touch, page buttons, group toggles, task actions and details.

- [ ] **Step 1: Add failing boundary tests**
  - Assert touch y positions `184 + n*66` map to the same row that is rendered at visible position `n` on every page.
  - Assert page up/down clamps to the first/last visible row and never indexes past `rows.size()`.
  - Assert touching a group header toggles that group, touching a child opens the child action menu, and touching the group checkbox marks the group header without changing the selected child unexpectedly.

- [ ] **Step 2: Implement input mapping using the canonical rows**
  - Derive the current visible page base once and map touch row to `base + localRow`; reject y values outside the actually rendered row count on the last page.
  - On collapse, move visual focus to the group header if the selected task is a hidden child; on expansion, preserve the group header focus and allow Down to enter the first child.
  - Keep `taskSelected` as a valid real task index before opening details/action menus, and do not pass a visible-row position where a task index is expected.

- [ ] **Step 3: Verify focused input tests and harness**
  - Run: `python tests/run_download_view.py` and the UI harness.
  - Expected: keyboard/touch/page boundary assertions pass and no collapsed-list row is visually or logically duplicated.

- [ ] **Step 4: Commit**
  ```bash
  git add app/source/download_ui.hpp tests/download_view_test.cpp
  git commit -m "Align download list touch and keyboard navigation"
  ```

### Task 3: Finish the unified sidebar layout and align hint cards

**Files:**
- Modify: `app/source/ui.cpp` (`SearchUi::drawSidebar`)
- Modify: `app/source/ui.hpp` only if the sidebar progress interface needs a small naming/contract clarification
- Modify: `app/source/main.cpp` and/or `app/source/download_ui.hpp` only if progress visibility must be made explicit
- Test: existing UI harness plus a focused sidebar geometry assertion if available

**Interfaces:**
- Consumes `SearchUi::SidebarProgress` with `show`, `active`, `waiting`, and `bytesPerSecond`.
- Produces one `下载任务` sidebar navigation item: progress text is inside that item only when `active > 0 || waiting > 0`; no separate progress card or reserved blank space.

- [ ] **Step 1: Add/extend failing sidebar layout variants**
  - Cover expanded and collapsed sidebar, zero tasks, active-only, queued-only, active-plus-queued, and non-download pages (game source/cloud).
  - Assert the download summary is absent for zero tasks, appears inside the download navigation row for nonzero tasks, and no independent progress card is drawn.
  - Assert all hint cards share the same bottom edge immediately above the exit row; the game-source hint card may start higher because it has more rows, but must not end higher than cloud/download hints.

- [ ] **Step 2: Remove stale progress-card geometry**
  - In `drawSidebar`, retain only the inline download navigation rendering.
  - Remove any `progressTop`, standalone progress card, and `hasProgress`-based subtraction from `hintTop` left over from the old two-block layout.
  - Compute `hintTop` solely from the fixed exit-row bottom anchor and `hintCardH`, so game-source hints move down to the same bottom alignment as every other section.
  - Preserve the no-task rule and ensure collapsed mode does not draw a phantom task count or speed.

- [ ] **Step 3: Run the UI harness**
  - Run the repository’s host framebuffer harness with all sidebar variants.
  - Expected: expanded/collapsed variants pass; game-source hints are visibly lower and bottom-aligned; download progress and download management occupy one sidebar item.

- [ ] **Step 4: Commit**
  ```bash
  git add app/source/ui.cpp app/source/ui.hpp app/source/main.cpp tests
  git commit -m "Unify sidebar download status and align hints"
  ```

### Task 4: Full verification, version/documentation synchronization, and delivery

**Files:**
- Modify: `Makefile`, `.github/workflows/build.yml`, `app/source/main.cpp`, required version-bearing core files, `README.md`, `docs/HANDOFF.md` only if the project version is advanced for this release.

- [ ] **Step 1: Run local focused tests and host tests**
  - Run download view tests, UI harness, and the existing host-test suite.
  - Expected: zero failures and no new warnings promoted to errors.

- [ ] **Step 2: Build the Switch target**
  - Run the repository Make target used by CI.
  - Expected: NRO build succeeds.

- [ ] **Step 3: Inspect the diff and verify constraints**
  - Confirm no standalone sidebar progress card remains, no task with `active == waiting == 0` produces progress text, and all input paths use visible-row mapping.
  - Confirm no credentials, real sharing URLs, or tokens were added.

- [ ] **Step 4: Commit and push to `main`**
  ```bash
  git add -A
  git commit -m "Fix collapsed download list and sidebar alignment"
  git push origin main
  ```

- [ ] **Step 5: Report CI truthfully**
  - Wait for the workflow and report the real run ID, commit SHA, `build`/`host-tests` conclusions, artifact ID and SHA-256 when available.
  - Do not deploy to FTP until CI is green and the user confirms the Switch is unlocked and Ntream is exited.

## Self-Review

- **Spec coverage:** Collapsed-list logic/display is covered by Tasks 1–2; sidebar block merging and no-task visibility are covered by Task 3; game-source hint downward alignment is covered by Task 3; build/test/delivery constraints are covered by Task 4.
- **Step scan:** Each task separates failing tests, implementation, verification and commit. The row-model contract is defined before the input and drawing changes consume it.
- **Type consistency:** The plan consistently uses visible row position for rendering/navigation and real `taskIndex` for task actions/details; `SidebarProgress` remains the existing interface.
- **Review focus coverage:** Each listed failure mode has an explicit test in Task 1, Task 2, or Task 3.
- **Proportion:** The plan limits changes to the existing download UI, sidebar renderer and focused harness/tests; it does not redesign the download core or unrelated pages.
