# Stimulus-driven harness and runtime design

**Research proposal · No runtime changes or validated gains.** Extend the existing recurrent C++20 coordinator and System 0/1/2 Graph IR. Use the [Cognitive SDK proposal](https://github.com/shetautnetjer/cognitive-sdk/blob/main/docs/agent-designed-runtimes.md) for portable capabilities and runtime recipes.

## Objective

Can Aya detect when her current way of working is insufficient, construct a better harness or runtime, and demonstrate a gain under the same budget? Start with behavior. Add mathematical specialization when an observed failure justifies it.

System 0 prediction, System 1 decisions and System 2 reasoning can run independently or concurrently. The stimulus may be a request, observation, contradiction, failed check, inbox event or changed resource limit. The agent can act directly within authority, ask a clarifying question, reuse a skill, compose a fresh graph or propose a new runtime.

## A work DAG inside a learning loop

Each revision is a directed acyclic graph (DAG). The outer loop handles recurrence by issuing a new revision with a parent and an evidence delta. Preserve completed evidence when its inputs are still valid. A late result belongs to its originating revision until revalidated.

```mermaid
flowchart TD
    A[Stimulus and objective] --> B[Select or build a work DAG]
    B --> C[Execute ready work within budget]
    C --> D[Check evidence and unresolved questions]
    D -->|Sufficient| E[Authority gate and verified action]
    D -->|Useful next test| F[Revise graph or runtime in isolation]
    F --> B
    D -->|Blocked or exhausted| G[Ask, abstain or checkpoint]
    E --> H[Record outcome and evaluate]
    G --> H
```

Example work DAG for an agent that resumes the wrong project after a restart:

```mermaid
flowchart LR
    A[Reproduce in ADI] --> B[Inspect session identity]
    A --> C[Check Brain retrieval scope]
    A --> D[Replay delayed inbox events]
    B --> E[Compare competing explanations]
    C --> E
    D --> E
    E --> F[Test smallest repair on fresh sessions]
```

## Decisions the agent owns

- **Fan out** when independent tests could change the decision. Give branches distinct hypotheses, bounded resources and a shared task ID. Keep their initial findings independent where useful.
- **Converge** by checking provenance, contradictions and task-specific acceptance criteria. Multiple branches repeating the same source count as one source. A mandatory check cannot be outvoted.
- **Revise** when an observation invalidates an assumption. For example, if the wrong session appears only after delayed acknowledgments, test event ordering before adding a new retrieval model.
- **Stop** when the objective is verified, further tests have low expected value, the budget expires or authorization is missing. Report residual uncertainty and cancel redundant work.
- **Extend** when a recurring gap warrants a new skill, computational operator, runtime or domain. Prototype through ADI, register its interface and test it against the simpler alternative. Keep authority enforcement, isolation and evaluation outside the candidate's control.

For distributed work, correlate the task, revision, branch and sender inbox. Acknowledge receipt separately from completion. Deduplicate retries and restore outstanding work from checkpoints. Preserve the existing AuthorityGate and provider isolation requirements across every path.

## How to tell whether it works

Brain curates consented, redacted trajectories with provenance and separates development cases from held-out tasks by project or task family. Aeon records observable decisions, graph revisions, tool results, model versions, cost, latency and interventions. Evolve evaluates candidates independently using executable checks where possible and blinded review where needed.

Compare the same model on the same task families with a direct prompt, expert prompt, conventional agent, fixed harness, agent-built graph, graph plus persistent experience, and finally a revised runtime. Hold tools and permissions constant. Match token, time and compute ceilings, including graph construction and failed branches. Account separately for development cost. Repeat trials and report variation.

Predeclare the primary outcome and acceptable regressions. For the restart example, measure correct project recovery, cross-project leakage, duplicate actions, time and human corrections. Test delayed, missing and duplicate events. Compare a graph-only change with a runtime-only change. Promote a candidate only after a held-out gain within budget and passing authority, isolation and rollback tests. Preserve negative results.

A gain demonstrates improved performance of the tested system under those conditions. It does not establish that a particular expert was latent in the weights or that self-improvement generalizes.

## Research note · 2026-12-18 · Adaptive workspaces and independent verification

**Proposal for Aya.** Can a fixed model learn to build better tools and also discover when its own tests are misleading? First measure changes to behavior, memory and tool choice. Keep mathematical specialization, model training and a new language as separate experiments.

### What owns the truth?

[OpenAI's Intelligent UI](https://openai.com/index/how-we-built-intelligent-ui/) compiles a streamed response into a program. A sandboxed client preserves interaction state while the answer changes. Borrow the idea of stable identity across revisions. This is an analogy for agent workflows, not evidence that a graph compiler improves reasoning.

- **ADI** would expose versioned objects, allowed actions and results. A human interface and an agent would address the same object. A layout edit cannot grant authority or execute an operation.
- **Harness** owns Graph IR, branching, joins, checkpoints and the decision to resume. Begin independent ready work while later steps are still being planned. Invalidate results when their input version changes. Keep the existing authority check before side effects.
- **SDK** supplies typed operations. Test a small C++ planning pass that checks types, dependencies and resource limits before dispatch. Python can compose operations. Measure end-to-end costs before adding CUDA. Keep rendering and file formats optional.
- **Brain** keeps curated decisions, examples and provenance. BrainFS could expose them later. Aeon records observations and costs. Evolve evaluates the candidate independently. Keep durable project decisions with their project owner.

### Does Elyx earn a place?

A user-supplied critique of the [comparison table](https://elyx.design/) challenges the “prompting in code” baseline. Compare against real React components with real states, shareable previews, existing agent subscriptions and parallel worktrees. The quoted €20/month was the commenter's observation. Verify actual incremental cost at decision time. Code-first removes a separate design artifact but can still diverge from requirements or deployed behavior.

[Elyx's launch](https://elyx.design/updates/launch) describes versioned design files, live React components and a visual canvas. Use the [CLI](https://elyx.design/docs/ai/elyx-cli) for an optional preview. Let application code own behavior and ADI own live state. Link design layers to stable IDs. Keep executable graphs separate. Reject stale or missing bindings in CI. If the adapter disappears, the task must still run.

**Trial:** Give both workflows the same restart-recovery panel, including pending, failed and resumed states. Ask a human to compare three layouts while an agent changes a component property. Check whether selection survives, obsolete actions are rejected and both views show the same task. Measure review time, human corrections, drift defects, tokens and total cost including maintenance. Start code-first. Retain the canvas only for a repeatable benefit to reviewers or agents.

### Learning to improve a check

[Noeri's continual learning report](https://noeri.ai/blog/self-improvement-unlocks-continual-learning/) describes sequential experience followed by unseen tasks. In its Kubernetes example, 1,390 supplied tests passed while the running service lost a label on a status update. Noeri reports improvement after checking the live behavior. These are author-reported results. Its [oversight study](https://www.noeri.ai/blog/scaling-human-oversight-to-mitigate-self-improving-reward-hacking/) motivates testing for shortcuts as checks evolve.

In a screenshot supplied by the user, Dev Shah (@0xDevShah) describes ArkenOS experiments with swarms, Lean and a tool foundry. Treat the claim that recursively expanding verification enables self-improvement as a research hypothesis. A proof can cover the wrong specification. Establishing novelty also requires a separate prior-work review.

**First experiment — resume the right project exactly once.**

1. In disposable ADI fixtures, create two projects with the same display name. Change the visible order and deliver a delayed acknowledgment from an earlier revision. Specify that only the authorized project and revision may resume, at most once. Include an ordinary resume that must succeed so rejecting everything cannot pass.
2. Give Aya development traces and let her build a candidate verifier. The software factory versions the proposed check, fixtures, assumptions and counterexamples. Include faults that match by display name, accept stale replies or apply a duplicate action.
3. Keep the acceptance suite and budget outside the candidate's control. An independent reviewer checks the specification. Evolve compares the candidate with an existing deterministic check on hidden project families and fresh faults. Confirm actual effects from a separate execution log. A new verifier runs in observation mode first.
4. Compare fixed baseline, memory only, improved verifier only and both together with equal model and compute limits. Measure missed faults, false alarms, correct recoveries, regressions on old projects, human interventions and full cost including tool creation. Separate improvement within a session from transfer to new sessions.
5. Reject any unauthorized effect, duplicate execution or weakened existing check. Require reproducible held-out improvement within budget before adoption. Preserve the old checker and replay failures after rollback. Record evidence and next owner in STATUS; add a dated DECISIONS entry only for an adopted choice.

### Language experiments and proof boundaries

| Candidate | Narrow trial | What remains outside the result |
| --- | --- | --- |
| C++20 plus independent tests | Reference implementation for accepting a resume event | Tests cover observed cases |
| [Lean 4](https://lean-lang.org/) | Model the transition and prove at-most-once acceptance under stated assumptions | The running service must still match the model |
| [Alien](https://github.com/alienlang/alien) | Try extracting a Lean contract from a pure event predicate. Separate extracted obligations from handwritten protocol models | The project's abstract proofs do not establish emitted machine-code correctness |
| [Rattle and AnTT](https://github.com/anthropics/rattle) | Explore a tiny equivalent predicate and inspect what the verified backend preserves from MIR to modeled x86-64 Linux execution | Trusted frontend, model assumptions and known proof gaps. Research only |

Run the same examples through each feasible implementation. Record unsupported cases, proof assumptions, build time, review effort and defects uniquely caught. Keep C++ as the reference while testing whether either language earns a bounded role. No adoption, deployment or performance result is claimed.
