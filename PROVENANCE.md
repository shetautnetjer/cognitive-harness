# Provenance

Extracted non-destructively with preserved Git history via `git subtree split --prefix=native/adi_harness` from private `shetautnetjer/ADI` at commit `751f678` (`main`).

- **Source history preserved:** `424eb67` -> `52dd50b` -> `c3cfba8` -> `3a7bca7` -> `0d095c0` -> `60bd6be` -> `751f678`
- **Initial release tag:** `v0.1.0` (experimental; `adi::harness::` namespaces and `adi-harness` CLI preserved)
- **Architectural boundary:** Independent of ADI OS; host/guest paths injected via `AuthorityPolicy`, CLI flags, or `AYA_HARNESS_*` environment variables.
