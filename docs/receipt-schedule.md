# LANG-21 / PTAH-33 · Scheduling receipt changes

Use `adi/harness/receipt_schedule.hpp` with
[Cognitive SDK cecd357](https://github.com/shetautnetjer/cognitive-sdk/commit/cecd357298b1f77cb7fed3cc5c29a7e6c684c054).
The original receipt protocol was exercised at 795cd05; this candidate pins
the same protocol plus corrected typed equation semantics.
The SDK verifies deltas against independently trusted scope, epoch and root.
The harness maps changes back to the work that read those receipts. An update
has two fields. `accepted` describes admission of the frame. `recheck` is a set
of work IDs to reopen. Neither confers permission to act.

```cpp
using adi::harness::ReceiptSchedule;
ReceiptSchedule schedule(
    {{"compile", {"headers", "flags"}}, {"run_tests", {"test_source"}}},
    {{"run_tests", {"compile"}}}
);
// For each frame, obtain all three pins from the authenticated host.
auto result = schedule.apply(frame, scope, epoch, root);
pending.insert(result.recheck.begin(), result.recheck.end());
```

Use one serialized instance per scope and immutable dependency graph. Supply a
nonempty set of receipt IDs for each job. The optional second map names upstream
jobs. A changed header therefore reopens both jobs above. Direct and transitive
readers, including cycles, are visited once per affected job. A receipt that
remains absent keeps reopening its readers on every update.

The first valid frame schedules all work. A rejected frame also schedules all
work and preserves the last good mirror. Send a replacement delta relative to
the last accepted root. Recovery forces a complete review. Recreate the
schedule and send a full initial frame when dependencies, scope or verifier
policy change. On exceptions or lost frames, block reuse and resynchronize.

The caller owns the pending queue and completion checks. Never clear prior
pending jobs because a later frame is empty. The host must cover every relevant
input and authenticate the current reference independently of the frame.
A matching digest cannot detect a shared omission. Run the existing authority
and freshness checks before any effect.

## Build the optional tests

```sh
cmake -S . -B build -DCOGNITIVE_SDK_SOURCE_DIR="$PWD/../cognitive-sdk" -DADI_HARNESS_TEST_RECEIPT_DELTA=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error
```

The default build keeps working against older SDK releases. Include the new
header only when the SDK also installs `adi/receipt_delta.hpp`. The new CI job
pins that SDK separately from the baseline and checks that all eight tests ran.
