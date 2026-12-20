# MarkerFlow Experience Log (Harness² Persistent Memory)

Evidence-backed lessons extracted from empirical runs, BTC checker tests, and
multi-agent integration. Every new optimization round MUST read this log before
proposing edits and append verified results afterward.

---

## Lesson 001 — Official BTC Checker Behavior (Empirical Verification)
- **Date:** 2026-12-20
- **Source:** Direct browser testing against `https://it-hackathon-2026.vercel.app/` (Thiên).
- **Evidence:**
  - Runs client-side JS + Web Worker, exact IEEE-754 `double` geometry (`pi * r^2` for circles).
  - Empty `{"placements": []}` -> `VALID`, `n = 0`, `WA = L * W`.
  - **All-or-nothing rule:** Any single bad set (overlap in set 2, 0.5 mm gap between sets, missing piece) returns `INVALID, Sets: 0, WA = L * W`.
  - Mirror flips or missing vertices are rejected immediately at JSON import (`Invalid layout file.`).
  - Clearance boundary verified: `1 - 5e-7 mm` -> `VALID`; `1 - 2e-6 mm` -> `INVALID` (confirms exact `eps = 1e-6 mm`).
- **Adopted Rule:** Both internal verifiers and benchmark checkers MUST default to strict all-or-nothing (`valid == false -> n = 0, WA = L * W`) and `eps = 1e-6 mm`. Never score partial sets as passing.

## Lesson 002 — Float Serialization & Procrustes Rigid-Error Trap
- **Date:** 2026-12-20
- **Source:** Web UI fallback integration test (Nhân).
- **Evidence:**
  - Fallback run reported `VALID` despite `max_rigid_error = 8.1e-6 mm` (> 8x over BTC's `1e-6 mm` limit), caused by coarse decimal rounding / loose fallback threshold.
  - Quân's C++20 solver outputting `%.10f` achieved `max_rigid_error <= 1.00e-10 mm` across all 1,000 training files.
- **Adopted Rule:** Always serialize coordinates with at least 10 decimal places (`%.10f`) and reject any rigid fit error `> 1e-6 mm`.

## Lesson 003 — High-Impact Nesting Breakthroughs on `ITHackathon/train/`
- **Date:** 2026-12-20
- **Source:** C++20 Core Solver profiling & sweeps (Quân, 1,000-file + 50-file + 10-file runs).
- **Evidence:**
  1. **Weak Y-gravity ceiling (~75%):** Greedy `MinMaxX` with `0.002 * y` let ~498 mm pieces float mid-sheet, splitting 1,500 mm columns into 2 instead of 3 pieces (wasting 33% height).
     - *Fix:* Exact flush-contact critical-Y tracks + Goldilocks gravity (`y_weight = 0.05..0.11`) + wall-hugging + Mated Super-Pairs + Transposed Horizontal-Band packing.
  2. **Convex decomposition explosion on curved seams:** Smooth curved garments generated 34–45 convex parts/polygon (`2,000+` part-pair checks per neighbor).
     - *Fix:* Conservative reflex-only outer simplification (`P_orig ⊆ P_simp ⊆ Hull`, zero AABB growth, preserving pockets `> 0.35 mm`) cut convex parts ~3x while strictly preserving clearance safety for `P_orig`.
  3. **Shrink-Strip GLS breakthrough:** Pushing slight-overflow strips (`6040.6 mm -> 6000.0 mm`) with Sparrow-style Shrink-Strip GLS cracked `set_000000` to `n = 30 (83.64%)` in `1.796s` and `set_000002` to `87.24%`.
  4. **High-piece-count warm-start:** 111 dense instances (`> 500` placed pieces) struggled under `3s / 1-thread` until a `< 15 ms` instant interlocking tiled-probe warm-start was added -> pushed full 1,000-file `fast` sweep to `1000/1000` valid, `77.14%` avg utilization in `2.60s` avg; 10-file `auto` (`15s, 8 threads`) hit `84.05%` avg utilization (`86.01%` of `n_max`).
- **Next Hypotheses to Probe Post-Merge:**
  - Compare `15s` vs `45s` vs `90s` (`8 threads`) on Thiên's `hard_15` subset; add stagnation early-stop so tie-breaker runtime isn't wasted when `n+1` cannot converge.
  - Cross-verify all 1,000 training files and all 25 synthetic edge cases (circles, deep pockets, 256 vertices, `n=0`) using Thiên's independent Exact Checker.

## Lesson 004 — Windows Cross-Component Integration Pitfalls
- **Date:** 2026-12-20
- **Source:** Multi-machine setup & testing (Quân, Thiên, Nhân).
- **Evidence:**
  - Atomic output overwrite on Windows (`MoveFileExA`) can briefly raise `PermissionError` if Python reads the same path mid-replace -> Web backend reader must wrap file reads in a short retry loop (3–5 retries x 20 ms).
  - Windows Store `WindowsApps\python.exe` can shadow MSYS2/system Python on PATH.
  - PowerShell 5.1 `Start-Process` leaves `.ExitCode` empty unless `.Handle` is cached prior to `WaitForExit()`.
- **Adopted Rule:** Build standalone static binaries (`-static` with MinGW `g++`) to eliminate Windows DLL conflicts; keep Python scripts pure-stdlib where possible; add safe read retries in IPC adapters.

## Lesson 005 — Full 3-Branch Merge & Independent Cross-Verification (WSL2 Linux + Windows Audit)
- **Date:** 2026-12-20
- **Source:** Merged `main` (`core/` + `checker/tests/benchmark/docs/` + `web/`) tested end-to-end on Linux `g++-15` (WSL2 Ubuntu) and Windows.
- **Evidence:**
  - **Zero merge conflicts** across 3 independent branches (`31 + 55 + 135` files).
  - **Integration bug caught & fixed:** `web/backend/adapters.py` passed `check_result` (dict) as the 3rd positional arg to `checker.svg_export.export_svg(..., color_mode="set")`; fixed to inspect 3rd param name (`color` vs `check`) and also skipped `tests/synthetic/manifest.json` in `web/backend/main.py`.
  - **Windows Smart App Control (`WinError 4551`):** Unsigned locally compiled `.exe` binaries (`solver.exe`, `checker_bin.exe`, `test_core.exe`) were blocked by Windows 11 Smart App Control on this host, while Linux builds via `core/build.sh` and `checker/build.sh` inside WSL2 Ubuntu compiled with 0 warnings and ran natively at full speed (and match Linux grading servers).
  - **Verified End-to-End Metrics (Independent C++20 + Python Exact Checkers, 0 parity mismatches):**
    - Core C++ tests: **9/9 PASS**; Checker parity tests: **27/27 PASS**.
    - `synthetic_25` (`auto 10s, 8T`): **25/25 VALID**, `65.05%` mean util (median `76.68%`), `603 / 772` sets, `WA = 62.90M mm²` (vs mock `41.58%` / `109.04M mm²`).
    - `representative_50` (`auto 10s, 8T`): **50/50 VALID**, `79.75%` mean util (median `80.21%`), `919 / 1,117` sets, `WA = 91.12M mm²` (vs mock `44.57%` / `249.41M mm²`, **-158.29M mm² waste**).
    - `hard_15` (`auto 15s, 8T`): **15/15 VALID**, `80.18%` mean util (median `81.15%`), `319 / 389` sets, `WA = 26.76M mm²` (vs mock `34.06%` / `89.02M mm²`, **+46.12 pts**).
    - Full `train_1000` (`fast 3s, 2T`): **1,000/1,000 VALID**, `17,764` sets, `77.03%` mean util (max `87.18%`), `2.62s` avg runtime, global `min_clearance = 1.000200 mm`, global `max_rigid_error = 1.01e-10 mm`.
- **Next Opportunities for Final-Round / Further Tuning:**
  - Deep concave / thin sliver synthetic cases (`syn_08` star 49.5%, `syn_11` 256-v concave 48.7%, `syn_14` 45°-only diag bar `n=1/5`, `syn_19` thin slivers 59.1%, `syn_23` exact tight kerf `n=2/5`) have clear headroom for specialized rotation-angle probing (`45°/±atan2` diagonal angles) and deeper concave pocket matching.

## Lesson 006 — Official BTC Demo Web App (`it-hackathon-2026.vercel.app`) Importer Quirks vs Competition Spec
- **Date:** 2026-12-20
- **Source:** Live browser diagnostic on `https://it-hackathon-2026.vercel.app/` testing real C++20 `build/solver` outputs (`Case A`, `set_000918`, `syn_03`, `syn_10`).
- **Evidence:**
  - Real `build/solver` output on official `Case A` (`R1`, `C1`, 2-set slice) imported cleanly and verified **`Status: VALID, Sets: 2, Piece count: 6, Waste area: 8,965,092.037 mm², Violations: 0`** on the official BTC website — proving 100% compatibility of JSON schema, `%.10f` precision, `vertices`/`center`, and `1.0002 mm` clearance.
  - Three frontend-only quirks uncovered on `it-hackathon-2026.vercel.app`:
    1. Hard **400-piece canvas cap** (`The 400-piece limit has been reached to keep the app responsive`).
    2. `Open JSON file` renames `pieces[i].id` to `"A"`, `"B"`, `"C"`, ... (pasting raw JSON into the left textarea preserves real piece IDs).
    3. `Import layout` on the demo web UI only accepts exact `{0°, 90°, 180°, 270°}` rotations (`<= 1e-6 mm` tolerance) and rejects arbitrary angles (`45°`, `30°`, `1°`, `0.5°`) with `"Invalid layout file."`, despite the problem statement and the site's own Rules slide specifying continuous `[0°, 360°)`.
- **Action / Guardrail:**
  - Keep continuous `[0, 2π)` as default per official competition specification; leverage `core/include/constraints/constraints.hpp` (`RotationPolicy`) if BTC ever enforces orthogonal-only angles.
  - On Demo Day, if live-importing into `it-hackathon-2026.vercel.app`, paste input JSON directly into the left textarea and pick a `<= 400`-piece `{0/90/180/270}` demo case (while showcasing full 360° continuous nesting & 1,000+ piece layouts in our own **MarkerFlow Studio**!).
