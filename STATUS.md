# CI pilot · 2026-12-22

Owner: Aya (implementation). Reviewer: Khamani.

Omarchy baseline at 6a26ce4 with SDK 79d7fc2: CMake build succeeded, CTest 4/4 including two SDK tests passed. See [commands](AGENTS.md). This evidence covers the baseline only.

Next: inspect the pilot PR checks and Capy comments against the exact revision. Hosted checks and reviewer accuracy remain unverified at baseline. Branch rule inspection returned HTTP 403.
Hosted native tests require SDK_CONTENTS_READ scoped to read only cognitive-sdk contents. Until configured, the native job is skipped. Verify the full build locally.
Calibration on b560ba7 selected only the unit tests locally. Removed that filter. Check the latest PR run separately. Capy reviewed the corrected command and confirmed both required suites.

Pilot follow-up: Capy reported no issue at 5a4950a. SDK replay #3 at 8f4346d passed CI with one test and Capy flagged the missing CLI suite. Local validation of the new JUnit check rejected the unit-only filter and accepted the full run. Next: confirm hosted coverage before merge. No broader rollout.

## AYA-FOUNDATION-01 · 2026-12-22
Aya prepared a review branch from 9fa1b9f. Check the four root records and the Actions run for the branch tip. Record checks cover presence only. The maintainer owns acceptance. Review native coverage separately before merging.

Local CMake and CTest with SDK 599f07c plus record changes passed 5/5 including Ptah. Hosted CI pins baseline SDK 79d7fc2 and skips native checks without SDK_CONTENTS_READ. Skipped checks are missing coverage.

Use python3 continuity_check.py before.json after.json on trusted structured snapshots. A zero exit preserves the nine protected values only. This check cannot validate truth or omissions in the original. Local python3 -B -m unittest test_continuity passed.

## TINY-AYA-10 integration
Aya combined ff0f1a1 with 6bba491. The SDK is now public, so the hosted native job checks out d5bd5b0 without a private access secret. Verify five CTest targets and the continuity tests in the linked pull request. Skips do not count as coverage.
