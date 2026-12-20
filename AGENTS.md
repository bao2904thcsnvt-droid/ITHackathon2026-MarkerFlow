---
description: MarkerFlow IT Hackathon 2026 engineering guardrails and Harness²-style self-improving optimization discipline.
---

# MarkerFlow — Workspace Guardrails & Self-Improving Harness

## 1. Immutable Competition Invariants (NEVER Violate)
- **All-or-nothing scoring (verified empirically on `it-hackathon-2026.vercel.app`):** Even 1 violation (clearance `< 1 - 1e-6 mm`, out-of-bounds outside `[-1e-6, L+1e-6] x [-1e-6, W+1e-6]`, rigid error `> 1e-6 mm`, flip/mirror, missing vertex, incomplete set) zeroes the entire submission (`INVALID, n = 0, WA = L * W`).
- **Safety margins:** Solver must enforce effective clearance `g_safe >= 1.0002 mm`, boundary margin `>= 0.0001 mm`, output coordinates with `>= 10` decimal places (`%.10f`), and pass exact IEEE-754 `double` verification before writing final JSON.
- **Generalization:** Read `L`, `W` dynamically from JSON; support both simple (possibly concave) polygons (3–256 vertices, CCW, collinear vertices allowed) and circles (`radius` integer `>= 1`, output `"center": [x, y]`). Never flip, never access network at runtime, never recognize test files.
- **Ranking:** Maximize complete sets `n` (minimize `WA = L * W - n * A_set`) first; tie-break by faster runtime (hard cap 120s/test; enforce safe internal deadline `< 115s`).

## 2. Multi-Agent Branch & Directory Ownership
- `core/` — Core C++20 solver (`feat/core-solver-quan`) -> builds `build/solver(.exe)`
- `checker/`, `tests/`, `benchmark/`, `docs/` — Exact IEEE-754 checker, 25 synthetic edge-cases, benchmark harness & report (`feat/checker-bench-thien`)
- `web/` — MarkerFlow Studio FastAPI + offline CAD UI (`feat/web-ui-nhan`)
- Never commit `data/`, `build/`, `node_modules/`, `.venv/`, `__pycache__/`, or `.agents/skills/markerflow-harness/runs/`.

## 3. Harness² Recursive Improvement Discipline
When optimizing the solver, checker, or web integration, activate the `markerflow-harness` skill and follow **Propose → Probe → Compose → Reflect**:
1. Read `.agents/skills/markerflow-harness/references/experience_log.md` BEFORE proposing changes so proven wins are preserved and dead ends are never repeated.
2. Probe every change quantitatively (Exact Checker 100% valid + stratified benchmark + synthetic edge cases).
3. Reject any candidate with even 1 geometric violation or timeout; keep only verified net improvements.
4. Reflect and append evidence-backed lessons (exact deltas + root causes) back to `experience_log.md`.
