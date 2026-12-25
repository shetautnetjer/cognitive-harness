# Cognitive Harness (`v0.1.0` Experimental)

[Research proposal: Stimulus-driven work graphs and runtime evaluation](docs/agent-designed-runtimes.md)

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

## License

The original work in this repository is available under the [MIT + NO CLAUDE License (MITNC-1.0)](LICENSE). Section 2 excludes Anthropic and the other parties defined there. Copies and derivatives must preserve the applicable notices and restrictions. See the license for the independent-user provision and full terms.

Third-party materials retain their original terms. This license does not cover external works linked from this repository.

[Receipt scheduling](docs/receipt-schedule.md) is an optional adapter for reopening work when Ptah evidence changes.

### Component scheduling

With a component-capable SDK, include `adi/harness/component_schedule.hpp`
and select `adi::harness::ComponentSchedule` for PTAH-36. Legacy
`ReceiptSchedule` still uses PTAH-33. Never select by parsing the incoming
frame. Begin each stream with a separately pinned baseline and recheck all
pending work after refusal. Scheduling confers no authority to act.
