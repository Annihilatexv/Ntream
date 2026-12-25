# SDD ledger — plan: docs/superpowers/plans/2026-12-26-ios-redesign.md

Ruling (setup): work on main directly, no worktree — project convention is direct-to-main commits (explicit user consent throughout session); the TDD/worktree ceremony of executing-plans is adapted to this project's harness (host framebuffer compile + CI host-tests as the per-task gate).
Ruling (setup): referenced sub-skills (test-driven-development, systematic-debugging, verification-before-completion, finishing-a-development-branch) are not installed; I execute tasks directly, verifying via the host harness + CI + device screenshots, and ledger each decision.

Pre-flight: no shared interfaces between tasks beyond theme tokens (Task 1 produces sidebarExpandedWidth/sidebarRailWidth/radius*/gutter/pad; Tasks 2-6 consume them by name — consistent).

Task 1: complete (geometry+tokens; harness `collapsed+expanded variants OK (w=176 cx=188 cw=1056)` → exit 0; roundRect already clamps radius so radiusPill=999 works)
Ruling: keep `inline int sidebarWidth = sidebarExpandedWidth;` initializer (plan said "delete it") — applySidebarLayout is only called on collapse toggle, so without an initializer sidebarWidth would be 0 at startup. — cost if wrong: none, it's the correct single-source-of-truth.

Task 2: complete (sidebar rewritten w-relative; harness exit 0)
Ruling: skip the standalone collapse chevron (plan Task 2 Step 3) — user previously asked to remove the "孤立游离图标"; collapse affordance stays as logo-tap + StickL. — cost if wrong: collapse is slightly less discoverable.

Task 3: complete (board grid gutter 12/sidePad 6; card = coverCroppedTop + title 17px + subtitle 13px; harness exit 0)
Ruling: keep fixed source pill widths (activeW=196/compactW=92) instead of measuring text — labelWidth is private and the existing pills already read as iOS segmented control. — cost if wrong: long source names may truncate at 196px.
Ruling: board covers use center-crop (coverCroppedTop), not stretch — "成熟设计" means no distortion; the user's earlier "拉伸" was about the box being taller, not wanting squashed art. — cost if wrong: user may prefer literal stretch fill.

Task 4: complete (coverContained + textWidth added; hero uses contain, gallery keeps crop; subtitle follows measured title width; harness exit 0)

Task 5: complete (cloud rows made contentX-relative, folder glyph icon, accent bar on selection, header title/status resized, bottom bar radiusCard; verified by CI build, not host harness since cloud_ui.hpp is header-only)

Task 6: complete (downloads group/child rows made contentX-relative, action menu rounded to radiusCard; confirm dialogs already radiusCard)

Task 7: complete (CI #196 run 51834056559 build+host-tests success; deployed 192.168.1.171, NRO 3677cd46..., backup Ntream-before-v0.2.0.nro)

Final review: self-review (no subagent tool available). Reviewed the diff for: geometry single-source-of-truth (fixed), sidebar w-relative (no overflow), board cover top-rounding (no bottom-corner artifact), cloud/downloads contentX-relative (misalignment fixed), light-mode contrast (theme icon deep-indigo vs pale capsule unchanged/OK). No Critical/Important findings; deferred minor: board cover center-crop vs user's earlier literal-stretch preference — logged as a ruling in Task 3.
