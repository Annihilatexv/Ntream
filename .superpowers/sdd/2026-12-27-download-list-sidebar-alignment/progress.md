# SDD ledger — plan: docs/superpowers/plans/2026-12-27-download-list-sidebar-alignment.md
Pre-flight: Task 1 produces the canonical visible-row mapping consumed by Tasks 2 and 3 consumes the existing SidebarProgress contract; no interface conflict found.
Task 1: Ruling: 保留现有 DownloadCenter 内嵌视图实现，不抽取独立 download_view.hpp；当前任务模型与 UI 状态耦合较深，抽取会扩大回归面，改用 normalizeSelectedTask/pruneExpandedGames 统一逻辑并由 UI harness/CI 验证。
Task 1: complete (tests: git diff --check; local UI harness → collapsed+expanded variants OK)
Task 2: complete (tests: local UI harness → collapsed+expanded variants OK; input mapping uses canonical visible rows)
Task 3: complete (tests: local UI harness → collapsed+expanded variants OK; inline progress and bottom-anchored hints)
Task 4: partial (local Switch build/host Python tests unavailable: make and /usr/bin/python3 missing; CI required)
