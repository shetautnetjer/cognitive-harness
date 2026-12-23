# Working in cognitive-harness

Read [PROJECT.md](PROJECT.md), [STATUS.md](STATUS.md) and [DECISIONS.md](DECISIONS.md) before changing contracts. Check nested guidance, current Git state and test evidence first. Khamani owns acceptance and scope. Contributors propose changes on branches.

## Review rules

- Flag a test command that omits either the unit/adversarial suite or CLI self-test, masks failure or accepts zero tests. Check names against CMakeLists.txt.
- For changes under include/ or cmake/, ask for compatibility evidence and the decision record or a reason it is unaffected.
- Keep CI read-only. Never commit credentials, logs containing private data or generated builds.
- Reproduce findings against the reviewed revision. Cite the file, observable effect and smallest check. Review comments are advisory.

## Local verification

From the repository root with a fresh build directory, run:

~~~sh
cmake -S . -B build -DCOGNITIVE_SDK_SOURCE_DIR="$PWD/../cognitive-sdk"
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure --no-tests=error
~~~

Record the tested revision, results, unresolved failures, owner and next action in STATUS.md or link the PR evidence. Check available tools before declaring a blocker.

## Evidence and continuity
Start with PROJECT.md, STATUS.md, DECISIONS.md and the checked-out revision. Inspect nested rules. Use graph search to locate dependencies and confirm edges against source or execution. Record the task, revision, test command, outcome, limitations, owner and next step before handoff. Keep unresolved conflicts and evidence references through compaction. Suggest instruction edits with a reproducible failure and rollback, then wait for owner acceptance. Keep private traces, credentials and local paths out of published reports.

## Learning policy
Pause disposable Boros fits. Reuse existing specialists first. Record candidate ID, parent digest or explicit genesis, data provenance, splits, baseline, retention suite, resource budget and rollback checkpoint before training. Save actual weights and evaluation receipts. Promote only after independent held-out improvement, retention and rollback tests.
Git owns source and reproducible evidence. Store approved cross-session findings in Supermemory and scoped operating decisions in Cognitum. Verify both against execution. Use CodeScene only on authorized files. Give reviewers minimal sanitized diffs.
