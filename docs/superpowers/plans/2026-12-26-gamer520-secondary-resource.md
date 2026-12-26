# Gamer520 二级下载页资源解析 Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Make Gamer520 games that place resources on a secondary download page (e.g. `https://www.gamer520.com/18165.html`) resolve and display their resource links/QR payloads on the native detail page, while keeping the primary article's intro/cover/screenshots.

**Architecture:** Pure helpers in `core/source/site.cpp` (`findSecondaryDownloadUrl`, `resolveSecondaryDownloadUrl`) are unit-tested in `tests/search_test.cpp` (already runs in CI `host-tests`). `fetchDetail` in `app/source/main.cpp` chains requests synchronously on its worker thread: primary page → `/go?post_id=...` → `window.location` target (`https://520.gamers520.com/<id>.html`) → merge secondary `links`/`resourceImages` into the primary `GameDetail` → existing `resolveEmbeddedResources` extracts embedded `api.qrserver.com` links with zero image downloads. Add `520.gamers520.com` to `bundledCaFileForUrl` so Switch trusts its YR1 certificate chain (verified live: `CN=520.gamers520.com` issuer `YR1` → ISRG Root YR).

**Tech Stack:** C++17, `httpsGet` (`core/source/http.cpp`), `parseSiteDetail` (`core/source/site.cpp`), resvg/Phosphor not needed.

**Spec:** This document is the spec.

## Verified Live Facts (from network requests on 2026-12-26)

- `GET https://www.gamer520.com/18165.html` → HTTP 200, 57671 B. Body has **no** `<div class="bdp-container">` (only CSS mentions `bdp-container`). Sidebar contains:
  `<a target="_blank" href="https://www.gamer520.com/go?post_id=18165" class="go-downblank btn btn--secondary btn--block"><i class="fa fa-cloud-download"></i> 立即下载</a>`
  and password badge `data-clipboard-text="..."` (password not required for public resources; do not log/share passwords).
- Current parser `site.cpp` line ~764 explicitly clears same-origin links (`anchorUrl.compare(0,base.size()+1,base+"/")==0`), and `excluded()` excludes `<aside>`, so the `/go?post_id=` link is dropped — detail shows 0 resources.
- `GET https://www.gamer520.com/go?post_id=18165` → HTTP 200, 136 B:
  `<script type='text/javascript'>window.location='https://520.gamers520.com/437.html';setTimeout(function(){window.close()},5000)</script>`
- `GET https://520.gamers520.com/437.html` → HTTP 200, 37935 B. Inside `<div class="entry-content ..."><div class="bdp-container">` there are `.bdp-card` cards for 百度网盘 / 夸克网盘 / 迅雷网盘 with `<img src="https://api.qrserver.com/v1/create-qr-code/?size=150x150&#038;data=https%3A%2F%2Fpan.quark.cn%2Fs%2F...">` and `.bdp-pwd-box`.
- TLS: `520.gamers520.com` certificate issuer is `YR1` (Let's Encrypt YR chain → ISRG Root YR), so it needs the bundled `gamer520-root-yr.pem` on Switch. The parser's `parseTag` decodes HTML entities (`&#038;` → `&`) — verified by `displayText` entity decoding and existing `imageUrl` (`parseTag` calls `displayText` on attr values).

## Global Constraints

- Version: `0.2.15` → `0.2.16` (or next free version on `origin/main` — check `git log origin/main` and current `Version` in `app/source/main.cpp` before bumping; another session pushes concurrently).
- Commit directly to `main`; if `git push` fails with non-fast-forward, `git pull --rebase origin main` (resolve only trivial version-string conflicts; never force-push). Check remote version again after rebase and keep the higher `x.y.z` with bump.
- Commit title ends with `in vX.Y.Z`.
- Do not commit real share URLs/passwords into repo fixtures: unit tests use **synthetic** `post_id` (`999999`) and synthetic `12345678abcdef` payload IDs, not the real harvested share links.
- Security: never follow arbitrary JS redirects — only `https://520.gamers520.com/<digits>.html` is accepted as the secondary resource page; `/go` links must be on `https://www.gamer520.com` with `post_id=<digits>`.
- At most 2 extra sequential HTTPS requests on the detail worker thread, each bounded by `job.cancel`, `limit` 4MB, and existing `httpsGet` timeouts (10s connect / 20s total). Never loop or follow open redirects.
- CI `build` + `host-tests` must both be `success`; report real run ID, commit SHA, artifact ID, ZIP and NRO SHA-256; deploy to `192.168.1.171:5000` (close app first; backup previous NRO).

---

### Task 1: Pure helpers + host tests (`findSecondaryDownloadUrl`, `resolveSecondaryDownloadUrl`)

**Files:**
- Modify: `core/include/ntream/search.hpp` (declarations), `core/source/site.cpp` (implementations)
- Test: `tests/search_test.cpp` (add `check(...)` cases; runs in CI `run_search.py`)

**Interfaces:**
- Produces: `std::string findSecondaryDownloadUrl(const std::string& body);` — returns canonical `https://www.gamer520.com/go?post_id=<digits>` or `""`. Matches either `href=".../go?post_id=<digits>"` (single or double quotes, absolute or root-relative) or `go-downblank` anchor href. Must not match `/go?post_id=` inside `<script>` comments if followed by non-digit or missing scheme. Cap `post_id` at 10 digits.
- Produces: `std::string resolveSecondaryDownloadUrl(const std::string& body);` — if `body` already contains a body `bdp-container` resource block, return `""` (caller can use `body` directly); otherwise extracts `window.location='...'` (single/double quote) and returns it ONLY if it matches `https://520.gamers520.com/<digits>.html` exactly (no query/fragment), else `""`.

- [ ] **Step 1: Add test cases to `tests/search_test.cpp`**

Use synthetic numbers only:
```cpp
const std::string syntheticPrimary =
  "<aside><a href=\"https://www.gamer520.com/go?post_id=999999\" class=\"go-downblank\">立即下载</a></aside>";
check(findSecondaryDownloadUrl(syntheticPrimary)=="https://www.gamer520.com/go?post_id=999999",
      "gamer520 secondary /go?post_id entry");
check(findSecondaryDownloadUrl("<div>no link</div>").empty(), "no false positive on non-redirect page");
check(findSecondaryDownloadUrl("<a href=\"https://evil.example.com/go?post_id=123\">x</a>").empty(),
      "reject non-gamer520 /go host");
const std::string syntheticGo =
  "<script type='text/javascript'>window.location='https://520.gamers520.com/99999.html';</script>";
check(resolveSecondaryDownloadUrl(syntheticGo)=="https://520.gamers520.com/99999.html",
      "resolve window.location to 520.gamers520.com");
check(resolveSecondaryDownloadUrl("<script>window.location='https://evil.example.com/1.html'</script>").empty(),
      "reject open redirect to non-520 host");
```
- [ ] **Step 2: Implement both helpers in `core/source/site.cpp` and declare in `core/include/ntream/search.hpp`**

Implementation notes:
- `findSecondaryDownloadUrl`: scan for occurrences of `"/go?post_id="` in `body`; check the character before the match is `=`/`'`/`"`/`/` (specifically: find preceding `href=` or root-relative `"/go?post_id=` or full `"https://www.gamer520.com/go?post_id=` / `'...'`); simplest safe approach: search for both `"https://www.gamer520.com/go?post_id="` and `"\"/go?post_id="` / `"\'/go?post_id="` (i.e. preceded by a quote character after `href=`). Extract digits until non-digit, require 1..10 digits and next char is quote (`'` or `"`), optionally also accept `&amp;`? Keep strict: digits followed by quote. Return `https://www.gamer520.com/go?post_id=` + digits. This rejects `evil.example.com` and HTML attribute text inside scripts that aren't quoted hrefs.
- `resolveSecondaryDownloadUrl`: search `"window.location"`, skip spaces, expect `'='`, skip spaces, expect `'` or `"`, read until matching quote (max 2048 chars). Validate prefix `https://520.gamers520.com/` then all digits (1..10) then `.html` (end of string).

- [ ] **Step 3: Compile & run `tests/search_test.cpp` on host via MinGW**

Check whether `search.cpp`/`site.cpp`/`share_link.cpp` compile with local g++ (they don't use curl in `site.cpp`/`search.cpp`). Run:
`g++ -std=c++17 -Wall -Wextra -Werror -Icore/include -Ithird_party core/source/search.cpp core/source/site.cpp core/source/share_link.cpp tests/search_test.cpp -o /tmp/search_test.exe && /tmp/search_test.exe`
Expected: exit 0, no failures. Also run `tests/run_share_save.py`-style local check only if python exists (it doesn't — use g++ directly).

---

### Task 2: TLS trust for `520.gamers520.com`

**Files:**
- Modify: `core/source/http.cpp` (`bundledCaFileForUrl`)
- Modify: `tests/run_trust_probe.py` (add handshake check with `gamer520-root-yr.pem` for `https://520.gamers520.com/`)

- [ ] **Step 1** Add `KnownHostGamer520Go = "https://520.gamers520.com/"` mapped to `BundledRootGamer520` in `bundledCaFileForUrl`.
- [ ] **Step 2** Add a curl probe block in `tests/run_trust_probe.py` mirroring the gamer520 block but with URL `https://520.gamers520.com/` and label `520.gamers520.com`. Do not assert a specific HTTP code (200 or 403 both prove TLS succeeded); only `probe.returncode != 0` fails.
- [ ] **Step 3** Local host compile check of `http.cpp` syntax via the stub header (as done before) — exit 0.

---

### Task 3: Chain requests in `fetchDetail` and merge resources

**Files:**
- Modify: `app/source/main.cpp` (`fetchDetail`, plus `bundledCaFileForUrl` unchanged there)

**Behavior** (inside `if(response.ok())` when `job.listing.sourceId=="gamer520"`):

1. `job.result = parseSiteDetail(job.listing, response.body);`
2. Keep primary `resourceContainers` etc. in mind. Compute whether we already have transferable links: `hasLinks = !job.result.links.empty() || !job.result.resourceImages.empty()`.
3. If `!hasLinks` (primary page has neither direct links nor resource images — exactly the 18165 case):
   - `goUrl = findSecondaryDownloadUrl(response.body)`
   - If `!goUrl.empty() && !job.cancel.load()`:
     - `goResp = httpsGet(goUrl, {}, 262144, false, &job.cancel)` (256KB limit)
     - If `goResp.ok()`:
       - `secondaryUrl = resolveSecondaryDownloadUrl(goResp.body)`
       - If `secondaryUrl.empty()` and `goResp.body.find("bdp-container") != std::string::npos` and contains `<div` with class bdp-container (simple `find("<div")` heuristic or try parsing): allow using `goUrl` directly if it contains `<div class="bdp-container"` (or class attr order variations — `goResp.body.find("bdp-container")` > 0 and `<div`).
       - If `!secondaryUrl.empty()` and `!job.cancel.load()`:
         - `secResp = httpsGet(secondaryUrl, {}, 4*1024*1024, false, &job.cancel)`
         - If `secResp.ok()`:
           - Copy `GameListing secListing = job.listing; secListing.pageUrl = secondaryUrl;`
           - `GameDetail sec = parseSiteDetail(secListing, secResp.body);`
           - Merge: for each `l` in `sec.links`, append to `job.result.links` if not duplicate (respecting 16 cap). For each `img` in `sec.resourceImages`, append to `job.result.resourceImages` if not duplicate and not equal to `job.result.cover` (cap 8 — the existing resource worker supports 8 candidates). Update `job.result.resourceContainers += sec.resourceContainers;` and `job.result.resourceCandidates = job.result.resourceImages.size();` Set `job.result.resourceStatus` to `"已跟随二级页面获取资源"` if merged non-empty, else leave default and keep primary diagnostics; append `" | 二级页: HTTP " + std::to_string(secResp.status)` to `resourceDiagnostics`.
4. Then run existing `resolveEmbeddedResources(job.result)` and `job.result.resourceDiagnostics = ...` prefix as before (keep existing status logic so `resourcesComplete` and the resource worker run unchanged).

Check: after merging `sec.resourceImages` (which contains `https://api.qrserver.com/v1/create-qr-code/?...data=https%3A%2F%2Fpan.quark.cn...` URLs), `resolveEmbeddedResources` resolves the embedded share URLs offline into `job.result.links` and clears `resourceImages`. Then the detail draw block displays them in `job.result.links` (with Quark share URLs becoming transferable → 夸克转存 works!). Verify in test with a unit test of the pure merge? The merge is in `main.cpp` (not host-testable without libnx); instead keep merge small (15 lines) and verify via live fetch test on host if possible, plus CI build.

Also check `app/source/main.cpp` line ~1565: the resource worker runs only when `!detailData.resourceImages.empty()`. After our merge, embedded `resourceImages` are resolved offline immediately in `fetchDetail`, so `links` is already populated before first draw — great UX (no delay).

---

### Task 4: Version bump, CI, deploy, docs

- [ ] **Step 1** `git fetch origin` and `git pull --rebase origin main` first to sync any concurrent pushes. Read current `Version` in `app/source/main.cpp` (e.g. `0.2.15`), bump minor patch to next value (`0.2.16`, or higher if origin moved).
- [ ] **Step 2** Update `README.md` + `docs/HANDOFF.md` describing the `/go?post_id=` → `window.location` (`520.gamers520.com`) → `bdp-container` secondary resource resolution and its strict host validation, plus the added TLS root mapping.
- [ ] **Step 3** Push, confirm Actions `build` + `host-tests` both `success`. Record run ID, commit SHA, artifact ID, ZIP/NRO SHA-256.
- [ ] **Step 4** Download NRO, verify `checksums.sha256`, deploy to `192.168.1.171:5000` via the Node deploy script (backup previous as `Ntream-before-vX.Y.Z.nro`). If app busy (`553`), ask user to close the app (do not loop).
- [ ] **Step 5** Save memory note with version, commit, CI run ID, hashes and deployment status.
