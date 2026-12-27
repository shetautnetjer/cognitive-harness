# Current status · 2026-12-27 UTC

## Foundation status: change-aware records gate · 2026-12-27 UTC

- Purpose: Replace presence-only checks with exact-PR change-aware records validation using the reviewed canonical SDK policy, separately pinned from every native compatibility SDK.
- Evidence: SDK policy revision [945979ea](https://github.com/shetautnetjer/cognitive-sdk/commit/945979ea62515861883ba5fb7d825488b5bfa9bd) passed its seven hosted jobs; the harness candidate retains the existing continuity test, native pins and required jobs, and runs the independent Foundation fixtures. Exact harness candidate CI remains to be qualified.
- Next action: Review the exact harness candidate diff and confirm all five hosted jobs, including the records gate, before promotion. The gate checks evidence freshness and record structure, not semantic correctness, execution authority or release qualification.

Owner: Aya (implementation); acceptance: Khamani. This is a dated source-and-CI snapshot, not a release or deployment.

## Latest verified core promotion

- [PR #16](https://github.com/shetautnetjer/cognitive-harness/pull/16) moved opt-in PTAH-37 component receipt scheduling into main at [`7a2165f128a3c156fd78a5716722d623b8027fda`](https://github.com/shetautnetjer/cognitive-harness/commit/7a2165f128a3c156fd78a5716722d623b8027fda) on December 25. At reconciliation, edge `c2863ea9a130984a7315d2655d2020367043ebab` was the same tree, one merge commit behind.
- Exact-main hosted evidence: [Foundation](https://github.com/shetautnetjer/cognitive-harness/actions/runs/51758574093), [Receipt scheduler](https://github.com/shetautnetjer/cognitive-harness/actions/runs/51758574084), and [Verification adapter](https://github.com/shetautnetjer/cognitive-harness/actions/runs/51758574145) completed with **5/5 jobs successful**. Separate CI lanes remain pinned: baseline SDK `d5bd5b0a03f8bcbb63ddf85b06754bbb76991bb4`, receipt scheduling SDK `5fb95728f53358d13cb72366deb76ae79015569a` with optional receipt tests enabled, and verification adapter SDK `31c6a446ebdd2a759281f5dd4c42061ae9a5833a`. These are not interchangeable with each other or current SDK main.
- The harness owns scheduling, budgets and authority checks. Explicit `ComponentSchedule` selects PTAH-36 using a component-capable SDK; legacy `ReceiptSchedule` remains PTAH-33. Hosts independently pin scope/epoch/root, own the pending queue, and reopen work after refusal. Missing input coverage is not cured by matching hashes; scheduling is never action authority.

Next: maintain the existing CI lanes, exact-head independent review and authority boundaries. PR #8 (additional SDK revision and installed PTAH-25 checkpoint bridge) remains on its separate review path; green main CI does not close that work. No runtime/configuration or release change is established here. Older candidate-era entries below are historical evidence, not the current merge queue.

# Current status · 2026-12-23 UTC

Owner: Aya (implementation). Reviewer: Khamani.

## Current verified CI and continuation

The public SDK pin `d5bd5b0a03f8bcbb63ddf85b06754bbb76991bb4` is checked out without a private access secret. [Harness PR #5](https://github.com/shetautnetjer/cognitive-harness/pull/5) merged to main at `f5292dcbfcbbd4865ad715c3e2f7e26b53f2ab4f`. [Post-merge Actions](https://github.com/shetautnetjer/cognitive-harness/actions/runs/51228074902) ran and passed records and native build/test jobs, including the required five CTest targets. This supersedes the historical skipped-native-test conditions below. The pinned SDK tree and current main must not be assumed identical.

Capy submitted a COMMENTED review on PR #5. Review is advisory; a comment is not approval or proof of execution. A changed head requires current-head checks. Branch protection configuration remains unverified.

TINY-AYA-10 is an isolated synthetic trial, not an installed production policy. [Published findings](https://github.com/shetautnetjer/cognitive-harness-research/blob/42403708dd1834dae63b1656a4fb89162c6d3753/findings/TINY-AYA-10.md) preserve the model's misses, constrained repairs and retention checks. Next: independently authored fault families and continuous multi-revision streams, with measured investigation cost; keep candidate P advisory.

## Historical CI pilot · 2026-12-22

Omarchy baseline at 6a26ce4 with SDK 79d7fc2: CMake build succeeded, CTest 4/4 including two SDK tests passed. See [commands](AGENTS.md). This evidence covers the baseline only.

At this historical baseline, hosted checks and reviewer accuracy were unverified. Branch rule inspection returned HTTP 403. At that time SDK_CONTENTS_READ was required and native was skipped without it; that dependency is superseded by the current public SDK pin above.
Calibration on b560ba7 selected only the unit tests locally. Removed that filter. Check the latest PR run separately. Capy reviewed the corrected command and confirmed both required suites.

Pilot follow-up: Capy reported no issue at 5a4950a. SDK replay #3 at 8f4346d passed CI with one test and Capy flagged the missing CLI suite. Local validation of the new JUnit check rejected the unit-only filter and accepted the full run. The subsequent hosted coverage is recorded above. No broader rollout.

## AYA-FOUNDATION-01 · 2026-12-22
Aya prepared a review branch from 9fa1b9f. Record checks covered presence only. The maintainer owns acceptance. Native coverage was evaluated separately before the later merge.

Local CMake and CTest with SDK 599f07c plus record changes passed 5/5 including Ptah. At that time hosted CI pinned baseline SDK 79d7fc2 and skipped native without SDK_CONTENTS_READ. That configuration is historical; skipped checks never count as coverage.

Use python3 continuity_check.py before.json after.json on trusted structured snapshots. A zero exit preserves the nine protected values only. This check cannot validate truth or omissions in the original. Local python3 -B -m unittest test_continuity passed.

## TINY-AYA-10 integration
Aya combined ff0f1a1 with 6bba491. The SDK is now public, so the hosted native job checks out d5bd5b0 without a private access secret. The current post-merge evidence and limits are recorded above. Skips do not count as coverage.

## VERIFY-DISPATCH-02 · ADE inspection adapter candidate
Local Release harness CTest 6/6 including SDK suites and the optional ADE adapter against real Z3 passed. The adapter accepts a reviewed SDK dispatcher and always leaves effect authorization false. No AuthorityGate changes, live hook, model promotion or deployment. Hosted exact-head checks and owner review outstanding.

## 2026-12-24 · LANG-21 / PTAH-33 · review candidate

Aya owns implementation from harness edge d07b052926d013ceb0beda76e06afc214079e6f7.
Clean builds passed 5/5 CTests with the baseline SDK d5bd5b0a03f8bcbb63ddf85b06754bbb76991bb4
and 8/8 with SDK 795cd05671ebec509d8dd7f168f214b666e54e6f and the optional
[receipt schedule tests](docs/receipt-schedule.md). Both runs include the harness
and SDK command-line self-tests. Check exact-head Actions and review the
dependency pin before integration. No authority policy, service or default
runtime change.


## SDK-FORMULA-BINDING-01 · local integration candidate

Separate candidate atop Harness #11 cc0e0d0. New ADE fixture rejects incorrectly declared snapshot fence against corrected SDK; original SDK falsely verified it. Release and Clang sanitizer suite 8/8 with candidate SDK, separate installed scheduler test passed. The review workflows now pin public SDK 31c6a446ebdd2a759281f5dd4c42061ae9a5833a; fresh hosted checks and combined receipt audit remain required.
