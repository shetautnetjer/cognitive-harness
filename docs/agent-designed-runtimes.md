# Stimulus-driven harness and runtime design

**Research proposal · No runtime changes or validated gains.** Extend the existing recurrent C++20 coordinator and System 0/1/2 Graph IR. Use the [Cognitive SDK proposal](https://github.com/shetautnetjer/cognitive-sdk/blob/docs/agent-designed-runtimes/docs/agent-designed-runtimes.md) for portable capabilities and runtime recipes.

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
