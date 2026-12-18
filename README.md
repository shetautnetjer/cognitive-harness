# Cognitive Harness (`v0.1.0` Experimental)

Portable C++20 recurrent cognitive coordination runtime: stimulus classification, System 0/1/2 Graph IR, cognitive non-interference, selective retrieval, calibrated uncertainty, fail-closed `AuthorityGate` (`AuthorityPolicy`), identity projection, and pluggable provider backends (`NullProvider`, `GuestIpcProvider`, `BrokerCommandProvider`, `AcpStdioProvider` with `PROB-007` isolation gate).

- **Depends on:** `CognitiveSDK 0.1` (`find_package(CognitiveSDK 0.1 REQUIRED)` or `-DCOGNITIVE_SDK_SOURCE_DIR=<path>` for offline builds).
- **Targets exported:** `CognitiveHarness::core` (backward-compatible `adi_harness_core` alias) and `adi-harness` CLI.
- **Namespaces preserved:** `adi::harness::` (`v0.1.0` experimental compatibility contract).

## Standalone Build (Against Installed `CognitiveSDK`)

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=/tmp/cognitive-sdk-prefix
ninja -C build
ctest --test-dir build --output-on-failure
```

## Offline Embedded Build

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCOGNITIVE_SDK_SOURCE_DIR=/path/to/cognitive-sdk
ninja -C build
ctest --test-dir build --output-on-failure
```

## Developmental research

[Domain discovery experiment](experiments/domain-discovery.md) covers work graphs, independent evaluation and durable replies between agents.
