---
name: markerflow-harness
description: >-
  Harness²-inspired recursive self-improvement workflow (Propose-Probe-Compose +
  persistent experience reflection) for optimizing the MarkerFlow IT Hackathon 2026
  nesting solver, exact checker, and web integration. Use when tuning solver
  algorithms, running A/B benchmarks, debugging geometric edge cases, or updating
  project lessons after experiments.
---

# MarkerFlow Recursive Optimization Harness

This skill adapts the two-level recursion architecture of Google Research's **Harness²**
(*Task-level Propose–Probe–Compose* + *Harnessing-level Experience Reflection*) directly
to the **IT HACKATHON 2026** fabric cutting layout project.

## Directory Layout

- [experience_log.md](./references/experience_log.md) — Persistent, evidence-backed
  lessons from past solver runs, BTC checker tests, and integration debugging.
- [reflect_run.py](./scripts/reflect_run.py) — Contrastive evaluator comparing
  baseline vs candidate benchmark summaries (`summary.json`) with a hard 0-violation gate.

## Workflow: Task-Level Recursion (Propose → Probe → Compose)

### 1. Ground in Experience (Before Editing)
Read [experience_log.md](./references/experience_log.md) to load known bottlenecks,
verified parameter zones, and failed hypotheses.

### 2. Establish Baseline Snapshot
Record baseline metrics on a fixed subset (e.g. `representative_50` + `hard_15` +
`tests/synthetic/`) using the independent Exact Checker:
- `valid_rate` (MUST be `100%` — all-or-nothing gate)
- `avg_n`, `total_waste_area`, `avg_utilization`, `avg_n_ratio` (`n / n_max`)
- `avg_runtime_s`, `max_runtime_s` (MUST be `< time_limit`)

### 3. Propose Contrastive Candidates
Formulate at most **2 focused hypotheses** per round:
- **Invariant Edit:** General speedup, geometry acceleration, or search quality gain
  that should help across all instances (e.g. tighter GJK pruning, smarter GLS restart).
- **Domain/Hard-Case Edit:** Targeted fix for the bottom-10 lowest-utilization or
  edge-case files (e.g. concave pocket filling, circle packing, high piece counts).

### 4. Probe & Compare Contrastively
Run the candidate on the exact same benchmark subset and compare using
[reflect_run.py](./scripts/reflect_run.py):

```powershell
python .agents/skills/markerflow-harness/scripts/reflect_run.py `
  --baseline path/to/baseline_summary.json `
  --candidate path/to/candidate_summary.json `
  --label "exp_name" `
  --hypothesis "Short description of the change"
```

### 5. Compose (Accept / Reject Gate)
- **HARD REJECT** if `invalid_count > 0` or `timeout_count > 0` or synthetic edge-case
  regression occurs — regardless of utilization gain.
- **ACCEPT** if `valid_rate == 100%` AND (`total_waste_area` improves by `>= 0.01 mm²`
  OR `WA` ties within `< 0.01 mm²` with faster runtime).
- If two candidates improve different instance families, compose their complementary
  parts into a single clean patch and re-probe.

## Workflow: Harnessing-Level Recursion (Reflect & Persist)

After every completed experiment or integration fix:
1. Run `reflect_run.py --append-log` (or manually update
   [experience_log.md](./references/experience_log.md)) with:
   - Exact metric deltas (`Δn`, `ΔUtil%`, `ΔWA`, `ΔRuntime`)
   - Root cause of why it worked or failed
   - Actionable rule/guardrail for future rounds
2. If a failure reveals a new permanent invariant (e.g. Windows file-lock race or
   precision threshold), promote it into the top-level `AGENTS.md` guardrails.
