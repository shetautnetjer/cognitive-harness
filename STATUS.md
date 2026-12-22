# CI pilot · 2026-12-22

Owner: Aya (implementation). Reviewer: Khamani.

Omarchy baseline at 6a26ce4 with SDK 79d7fc2: CMake build succeeded, CTest 4/4 including two SDK tests passed. See [commands](AGENTS.md). This evidence covers the baseline only.

Next: inspect the pilot PR checks and Capy comments against the exact revision. Hosted checks and reviewer accuracy remain unverified at baseline. Branch rule inspection returned HTTP 403.
Hosted native tests require SDK_CONTENTS_READ scoped to read only cognitive-sdk contents. Until configured, the native job is skipped. Verify the full build locally.
Calibration on b560ba7 selected only the unit tests locally. Removed that filter. Check the latest PR run separately. A manual Capy request is pending confirmation.
