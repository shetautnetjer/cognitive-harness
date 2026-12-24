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

## PTAH-25 compatibility proposal · 2026-12-24

Aya for Khamani. Local replay on harness 9b6fe95 with SDK d5bd5b0
and 7e4a15d and standalone Ptah 94c480c. Run the foundation workflow
commands in fresh checkouts, including ci/native.sh for each SDK and
the two installed bridge scripts for PTAH-25. GCC passed 5/5, 6/6
and 20/20 respectively. Clang ASan/UBSan passed 5/5, 6/6 and 18/18
without the optional OpenMP tests. Both installed bridge runs passed.
The clean-merge shell accepted only all-success in 216 local combinations.
Hosted results for this change remain unverified. Next, review the patch
and confirm all three prerequisites and the gate on a current PR revision.
No merge or deployment authorized.
