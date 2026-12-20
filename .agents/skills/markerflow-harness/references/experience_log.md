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
