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

## Experimental COG-01 work planner

Use the matching COG-01 SDK review branch. Give the offline CLI a snapshot on stdin. No provider, secrets or GPU required.

```sh
echo '{"kind":"EXPLICIT_TASK","raw_text":"Schedule checks","attachments":{"work_board":{"goal":"validate","revision":"r1","workers":2,"budget":3,"jobs":[{"id":"build","needs":[],"cost":2},{"id":"test","needs":["build"],"cost":1}]}}}' | adi-harness turn --no-identity --max-llm-calls 0
```

Read result.work_plan.status and result.work_plan.selected (job IDs). Only dispatch returns work. Complete means all required passes are present in the supplied snapshot. Conflict means a confirmed failure, deferred means no ready job fits, invalid means the board is malformed. Never interpret process exit alone as completion. A planning turn cannot also request an action. Only send work_board in attachments.

Use unique nonempty IDs, a DAG, 1 to 256 jobs, costs 1 to 1000000, budget 0 to 1000000 and workers 1 to 64, all integers. Optional score 0 to 1 ranks ready checks by score divided by cost, ties by ID. Default zero. The coordinator charges work, runs the selected jobs and resubmits with the remaining budget. Example job receipt field:

```json
{"revision":"r1","kind":"observed","verdict":"pass","evidence":"run-21/build"}
```

The trusted coordinator must supply the full manifest, bind revision to all inputs, discard obsolete dependent receipts, and check evidence references before submission. A matching observed pass or fail counts only after its prerequisites pass. Predicted receipts never settle checks. Boards are caller data, not authorization to act. Use independent checks before promoting a candidate.

Experimental opt-in: set board.ranker to boros-cog01 and replace each job score with signals, a ten-integer array (maximum votes, minimum votes, single-field effect, observed read, changed field count, deletion, maximum absolute jump, any positive jump, zero replacement, prior claim value). This model is specific to LANG-17 synthetic claim checks. It returns clipped routing scores and a model identifier. Scores are not calibrated probabilities. Validation and mandatory checks still apply. Omit ranker for unrelated tasks.

## COG-02 · Independent capability trials

The offline command `adi-harness trial` accepts JSON on stdin. On discovery the current SDK plans each board and the harness reports differences from the examiner's expected plans. Only a disagreement proposes two local repair tickets. The host maps IDs to fresh workers. The CLI cannot launch agents, apply patches or grant permissions.

```sh
echo '{"mode":"discover","cases":[{"name":"empty","board":{},"expected":{"status":"invalid","selected":[]}}]}' | adi-harness trial
```

For independent grading, run an unchanged examiner binary in verify mode. Pass the same cases and a separate observations object keyed by case name, containing only candidate plans. Require complete coverage and exact agreement. Verify never assigns work. Read result.status even on exit zero. A mismatched set returns reject. A malformed request returns invalid. The SHA-256 field identifies normalized inputs for replay. The trusted host owns the expected outcomes and must pin them before running candidates. Comparison assumes local, bounded, well-formed examiner fixtures. Keep the judge separate from the candidate.

For cross-revision reuse in ordinary work_board turns, use the COG-02 SDK. Jobs on the old and current boards need stamps identifying local check inputs. The previous field contains the earlier board. Inspect retained as well as selected, and verify the original evidence independently. See the [SDK contract](https://github.com/shetautnetjer/cognitive-sdk/blob/cog-02/docs/work-history.md).

## COG-03 · Select checks from observed inputs

Build with the COG-03 SDK. The local `adi-harness reopen` command accepts one JSON request on stdin. It compares each recorded read against the current raw snapshot. Provide a nonempty basis binding the program and environment, values (ten integers 0–9), and crystals (1–256). Each crystal has a unique string id, the original basis, boolean complete, reads keyed by decimal field index, and stats. Each of ten stats pairs stores the number of output changes in eight one-field probes and summed absolute effects (each capped at 100). This bounded schema is a research adapter. For arbitrary data use the SDK read audit directly.

```sh
echo '{"basis":"p","values":[1,2,3,4,5,6,7,8,9,0],"crystals":[{"id":"total","basis":"p","complete":true,"reads":{"2":1},"stats":[[0,0],[0,0],[8,16],[0,0],[0,0],[0,0],[0,0],[0,0],[0,0],[0,0]]}]}' | adi-harness reopen
```

The status is stable, reopen or invalid. On reopen execute the selected IDs (at most two), collect new values and traces, and submit again. Honor the required flag. A recommendation is the experimental Boros score threshold. It cannot waive a check. Unknown evidence triggers rechecking. On invalid or execution failure never reuse unverified answers. The default sensitivity order uses probe hits then magnitude. Supply ranker = boros to order by clipped scores. These scores are uncalibrated. The command never executes jobs or contacts a provider.

The host is responsible for intercepting all meaningful reads and validating the basis and receipts. Do not mark a partial log complete. Compare the [experiment and model export](https://github.com/shetautnetjer/LANG-01/tree/cog-03/cog03).

## COG-04 · Specialist training and review

Build with the matching COG-04 SDK. The local command `adi-harness specialist` reads one JSON object on stdin. Provide task (link or test), stage (screen, monitor, select or audit) and rows. Every row has a unique build string, observed integer bits and equal-length baseline and v1 arrays of scores in [0,1]. Include v2 for select and audit. Include frozen (baseline, v1 or v2) for audit. Use four entries per link row or fifteen per test row, in the order defined in [tools/specialists.py](tools/specialists.py). Check both the envelope and result. On error run the complete suite and disregard model advice.

The separately invoked Python host uses the native turn planner with two CPU jobs, zero LLM calls and no external actions. It fits and replays two portable Boros networks, binds checkpoints to the training examples, posts completion receipts and evaluates the models via the C++ command. Only the host reads data or executes training. Keep evidence and the split under caller control. A recommendation only affects test order. Retiring a model preserves the checkpoint for future experiments.

See [COG-04](https://github.com/shetautnetjer/LANG-01/tree/cog-04/cog04) for pinned inputs, offline replay commands, the prospective test and negative results.
