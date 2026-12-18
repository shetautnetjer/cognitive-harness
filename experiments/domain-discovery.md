# Can Aya discover when a domain earns its place?

Design experiment · 2026-12-18 · No runtime change or deployment

Give Aya an outcome and a budget. Can she identify a recurring unmet need, design and build a bounded capability, define how agents communicate with it, test it independently and show why it deserves to remain a domain? Credit an equally successful decision to reuse an existing skill or retire a redundant service.

The proposed short mission for each turn is “Automate Your Automation. Learn from verified experience. Choose how to investigate, compute and collaborate. Demonstrate what improves future work.” Preserve the existing protected mission, identity and authority. Keep the full research question in the evaluation plan. Test whether adding the short reminder improves decisions under a fixed context budget.

## A work graph within a learning loop

A single attempt has acyclic dependencies. Aya can take a direct path, branch when useful and join only the evidence needed for a decision. An unresolved contradiction starts a new versioned attempt. Record which earlier result it challenges. Never make a node depend on its own descendant.

```mermaid
flowchart TD
  G[Goal and scope] --> N[Identify gap]
  N --> R[Check existing capabilities]
  N --> E[Find examples and failures]
  E --> D{Choose smallest solution}
  R --> D
  D --> U[Reuse or adapt]
  D --> P[Prototype isolated domain]
  D --> S[Defer with reason]
  P --> I[Test interface and recovery]
  I --> V[Compare outcomes]
  U --> V
  V --> H[Report evidence and handoff]
  S --> H
```

The outer loop can revisit the same objective. Stop on completion, cancellation, exhausted budget or insufficient evidence to justify another attempt. Durable work records let a later session resume without depending on the lifetime of a model conversation.

```mermaid
flowchart TD
  A[Aya selects work] --> W[Run one work graph]
  W --> T[AEON records outcomes]
  T --> B[Brain curates dataset]
  T --> M[AEON measures costs and failures]
  B --> X[Evolve evaluates on held-out tasks]
  M --> X
  X --> Q{Independent review}
  Q -->|Approved| L[Retain capability or lesson]
  Q -->|Regressed| F[Revert or retire]
  Q -->|Uncertain| K[Record open question]
  F --> C[Checkpoint]
  L --> C
  K --> C
  C -->|Eligible new work| A
```

## How a factory reports back

Use the existing Agent Board thread and durable inbox. See agent-board ADR 0001 and the separate reply and acknowledgment operations in its CLI. Treat the lifecycle below as a proposal for all factories. A transport ACK alone cannot establish task success.

1. The sender registers a scoped request with a task ID, thread, event ID, authorized recipient, deadline, budget, acceptance test and expected artifact. The factory advertises its version, inputs, outputs, limits, status lookup and cancellation interface.
2. The recipient acknowledges delivery as read or processed. Send a separate acceptance, decline or blocked status to the original sender's inbox, correlated by thread and in-reply-to. Include who owns the next action. Route peer requests back to the requesting peer even when Aya is offline.
3. Persist the result before reporting completion. Reply with outcome, artifact version, verification evidence and costs. Keep failed, cancelled and expired attempts distinguishable. A late success cannot reopen a cancelled task.
4. Expect at-least-once delivery. Use a stable sender and idempotency key per logical operation, distinct keys for different transitions, and reconcile durable status after a crash before repeating side effects. Retry missing reports from saved outcomes. Escalate an overdue request within its budget.
5. Routine reports and receipts are passive. Never acknowledge an ACK with another ACK. Wake a runtime only for an authorized actionable event, with expiry, deduplication and hop limits. Recheck permissions on resume.

ACP can connect compatible agent sessions. A2A is a candidate for remote peer tasks. MCP tools and notifications can expose board operations. An event bus can carry alerts. Verify each adapter's capabilities and recovery behavior before relying on it. The board owns durable delivery and task correlation. The application owns its results. No dependency on a proposed MCP version or an additional broker.

## Start with existing skills

Keep the default small. At a decision point ask what evidence could change the next action, whether an existing capability suffices and how the result will be checked. Allow a direct answer or a decision to stop.

- Project Foundation locates the project owner, current decisions, evidence and handoff destination.
- Poteto guides implementation scope, review and verification. Select Superpowers procedures for ambiguous design, debugging, testing or review when useful. Resolve overlapping instructions once and retain references to the originals.
- Compare direct skill selection with a thin Aya skill that routes to these existing procedures. Promote it only if it improves transfer or reduces work without lowering quality. Keep provider and model assignment interchangeable.
- Use Herdr from an eligible managed session for terminal continuity and scoped web research for missing evidence. Checkpoint goal, scope, owner, completed nodes, pending replies, artifact references, remaining budget and next decision outside the terminal. On restart reconcile ownership and cancellation first. ADI is a candidate isolated workspace for prototypes and software factory experiments.

## From episodes to independent evaluations

AEON defines observable events and checks trace coverage with Evolve. Capture attempt and parent IDs, evidence available at decision time, action, tool version, outcome, latency, cost and verification reference. Mark missing observations as unknown.

Brain curates authorized episodes into reproducible dataset versions. Link approved swarm events to tests, commits and corrections. Deduplicate related runs, redact sensitive data, retain failures and record provenance, usage rights and supersession. Keep raw sessions with their owners. Start with versioned manifests and source references. BrainFS is a future view with no prerequisite role.

Evolve defines scoring and locks held-out projects and later time periods before optimization. Keep related trajectories in one split, exclude future outcomes from inputs and isolate protected answers from the candidate. AEON reports measurements. Evolve independently checks regressions and whether a simpler approach performs as well.

## First demonstration

Give Aya a synthetic inbox of project requests and ask her to ensure each requester receives a verified result after an interruption. Leave the design open. Include a one-off task where a new service would waste effort and a repeated workload across projects. Test duplicate handoffs, two independent senders, offline recipients, a worker crash after saving output, cancellation and late delivery. No real mail or external publication.

Compare ordinary tools, existing skills, adaptive skill selection and the proposed domain under the same model, authority and total budget. Repeat on unseen projects. Count correct verified replies, wrong recipients, duplicate effects, lost work, recovery time, unnecessary wakeups, total cost and maintenance effort. Any unauthorized action or wrong-recipient disclosure fails the trial. Require a repeatable improvement over the simplest passing baseline after build and upkeep costs. Preserve negative results, a rollback path and a retirement decision. The candidate may propose improvements while the evaluator and promotion decision remain independent.
