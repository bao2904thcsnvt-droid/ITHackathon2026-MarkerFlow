# IT Hackathon 2026 — Core Solver Engine (`core/`)

High-performance, pure **C++20 + OpenMP** 2D irregular cutting-stock / marker-making solver engineered for maximum complete-set count (`n`), strict IEEE-754 geometric exactness (`%.10f`), and clean modular extensibility for the Finals round.

---

## 1. One-Line Build

**Windows (PowerShell — `g++ -O3 -std=c++20 -fopenmp`, standalone static binary):**
```powershell
powershell -ExecutionPolicy Bypass -File core/build.ps1
```
*(Optional: add `-UseCMake` for parallel Ninja/CMake build, `-Tests` to also compile `build/test_core.exe`.)*

**Linux / macOS:**
```bash
bash core/build.sh
```
*(Optional: `--cmake`, `--tests`.)*

**Output binary:** `build/solver.exe` (Windows) or `build/solver` (Linux/macOS). Zero external binary dependencies.

---

## 2. CLI Interface

```text
build/solver --input <in.json> --output <out.json> \
             [--time-limit <sec, default 110>] \
             [--threads <int, default 0=auto>] \
             [--seed <int, default 42>] \
             [--strategy <auto|fast|block|gls, default auto>] \
             [--progress-jsonl <path>]
```

- **Atomic output**: On every verified improvement of `n` (and on completion, including `n = 0` as `{"placements": []}`), the solver writes to `<output>.tmp` and atomically replaces `<output>`.
- **Realtime progress (`--progress-jsonl`)**: Appends and flushes a JSON line on every improvement, periodically (~0.5 s), and once with `"is_final": true` at termination:
  ```json
  {"ts_ms": 420, "stage": "mated_constructive", "n": 28, "waste_area": 1974007.30, "utilization": 0.7807, "is_final": false}
  ```

---

## 3. Modular Architecture

```text
core/
├── CMakeLists.txt
├── build.ps1 / build.sh
├── include/
│   ├── core/          # types.hpp, timer.hpp, json_io.hpp (zero-dep JSON + atomic %.10f writer)
│   ├── geometry/      # vec2.hpp, polygon.hpp, decomposition.hpp, piece.hpp, collision.hpp,
│   │                  # spatial_grid.hpp, verifier.hpp (independent exact verifier)
│   ├── constraints/   # constraints.hpp (FabricSheet, ClearanceRule, RotationPolicy + Finals hooks)
│   └── strategies/    # constructive.hpp, block_tiling.hpp, gls_optimizer.hpp, solver_engine.hpp
├── src/               # Matching implementation units + CLI main.cpp
└── tests/             # test_core.cpp (GJK/SAT oracle, concave pockets, circles, 256-vert, n=0, collinear)
```

### Key Algorithmic & Engineering Highlights
- **Exact Vector Geometry (`geometry/`)**:
  - Unified `Polygon` (3–256 vertices, preserving exact original count & CCW vertex order via direct rigid transform `Rot(theta) + t` with `%.10f` output) and `Circle`.
  - Lossless collinear cleanup (`< 1e-11 mm`) + conservative reflex-only outer simplification (`P_orig ⊆ P_simp ⊆ Hull`, zero AABB growth, preserves all concave pockets `> 0.35 mm`) + ear-clipping & Hertel-Mehlhorn convex decomposition + whole-piece convex hull 1-GJK reject + zero-copy shifted 2D GJK/SAT + 2D Spatial Hash Grid.
  - Independent **Internal Exact Verifier** checks `%.10f`-rounded coordinates for complete sets, `[0, L] × [0, W]` bounds, Procrustes rigid-fit error (`<= 1e-6 mm`, actual `< 1e-10 mm`), and raw vertex-to-edge pairwise distance (`>= 1.0 mm`; internal solver enforces `g_safe = 1.0002 mm` and boundary inset `0.0001 mm`).
- **Extensible Constraints (`constraints/`)**:
  - `FabricSheet` (supports dynamic `(L, W)` and `DefectZone` hooks), `ClearanceRule` (`g_safe = 1.0002`, per-pair clearance hook), `RotationPolicy` (continuous `[0, 2π)` with discrete/interval grain-direction hooks for the Finals).
- **4-Tier Anytime Hybrid Engine (`strategies/`)**:
  - **Tier 0 — Preprocessing & Upper Bound**: Computes exact `A_set`, `n_max = floor((L*W)/A_set)`, immediate `n = 0` rejection if any piece cannot fit, early-exit when `n == n_max`, and precomputes tight 2-piece **Mated Super-Pairs** (head-to-tail interlocking pairs unpacked into individual pieces).
  - **Tier 1 — Instant Probe Tiling + Parallel Constructive**: ~50 ms strip-density probe + `< 15 ms` interlocking warm-start tiling (`probe_tiling`), followed by parallel Mated-Pair, Global Multi-Set, and Transposed Horizontal-Band constructive recipes with exact critical-Y flush stacking, monotonic per-type left-frontier caching, concave pocket probing, and gravity + micro-angle contact sliding.
  - **Tier 2 — Periodic Interlocking Block Nesting**: Optimizes compact `k`-set blocks (`k = 1..6`) with strip GLS compression, tiles via exact binary-search interlocking (direct & 180°-rotated complementary pairs), backfills remaining cavities/tail, and exports tight overflow seeds to Tier 3.
  - **Tier 3 — Sparrow-Style Collision-Driven Continuous GLS + Smart Early-Stop**: Multi-threaded Shrink-Strip GLS (proportional accordion scaling + fast Gauss-Seidel separation sweep + continuous `(x, y, θ)` descent + Guided Local Search pair weights + low-density teleport + local Ruin & Recreate) paired with Direct-Insert GLS, plus calibrated Smart Early-Stop to exit early when `n+1` stalls or is geometrically unreachable (winning runtime tie-breakers).
  - **Tier 4 — Safety Polish, Signal Safety & Hard Deadline Guard**: Micro-separation safety polish (`1.0003 mm`) + 100% independent verification (`set_id` contiguous `1..n`, no-flip orientation, Procrustes rigid-fit `<= 1e-6`, pairwise clearance `>= 1.0`) before every atomic disk write + `SIGINT`/`SIGTERM` graceful shutdown + strict hard deadline buffer.

---

## 4. Running Unit Tests

```powershell
powershell -ExecutionPolicy Bypass -File core/build.ps1 -Tests
.\build\test_core.exe
```

Covers: GJK/SAT vs independent brute-force oracle (2,000 random pairs), concave decomposition & cavity nesting (U/T/Star + polygon & circle inside concave pocket), pure circles, mixed circles + polygons, 256-vertex concave gear, `n = 0` cases, collinear vertices, single-thread (`--threads 1`), all 4 strategy modes, atomic output JSON, and `--progress-jsonl`.
