# Third-Party Open-Source Licenses & Dataset Attribution

MarkerFlow (IT Hackathon 2026) strictly complies with **Điều 9.2, Điều 10.2, Điều 11.1, and Tiêu chí 6** of the IT Hackathon 2026 Competition Rules. All third-party libraries and datasets used are permissive open-source or officially provided by the competition organizers.

---

## 1. Core Solver (`core/`) & Exact Checker (`checker/`)
- **C++20 Standard Library + OpenMP (`g++` / GCC runtime):** Zero external C++ third-party libraries; custom zero-dependency JSON parser, GJK/SAT, Ear-Clipping/Hertel-Mehlhorn convex decomposition, and exact vector verifier authored directly by the team.
- **Python 3 Standard Library (`checker/exact_checker.py`, `checker/svg_export.py`, `benchmark/`):** Zero external runtime dependencies (Python Software Foundation License v2).

## 2. Web Backend (`web/backend/`)
| Package | Purpose | License |
| :--- | :--- | :--- |
| `fastapi` | Local REST + SSE backend server | MIT License |
| `uvicorn` | ASGI local server | BSD-3-Clause License |
| `starlette` | ASGI web framework (dependency of FastAPI) | BSD-3-Clause License |
| `pydantic` | Data validation (dependency of FastAPI) | MIT License |
| `python-multipart` | Local JSON file upload handling | Apache-2.0 License |
| `numpy` | Geometric array math in fallback adapter | BSD-3-Clause License |
| `pytest` (dev/test only) | Automated unit & parity test suite | MIT License |

## 3. Web Frontend (`web/frontend/` — Bundled 100% Offline)
| Package | Purpose | License |
| :--- | :--- | :--- |
| `react` / `react-dom` | UI rendering | MIT License |
| `vite` / `@vitejs/plugin-react` | Static offline asset bundler | MIT License |
| `typescript` | Static type safety | Apache-2.0 License |
| `tailwindcss` / `postcss` / `autoprefixer` | Utility-first CAD UI styling | MIT License |
| `lucide-react` | Vector UI icons (bundled locally) | ISC License |
| `@fontsource/inter` | Offline UI typeface (no external CDN) | SIL Open Font License 1.1 (OFL-1.1) |
| `@fontsource/jetbrains-mono` | Offline monospace CAD coordinates font | SIL Open Font License 1.1 (OFL-1.1) |

## 4. Datasets & Official Resources
- **IT Hackathon 2026 Training Dataset (`https://github.com/miqua2308/ITHackathon.git`):** 1,000 garment cutting layout files provided officially by the IT Hackathon 2026 Organizing Committee (HCMIU) & Sponsor (PPJ Group) for training and evaluation. Stored locally under `data/` (excluded from Git via `.gitignore`).
- **Official Demo & Verifier Reference (`https://it-hackathon-2026.vercel.app/`):** Used strictly for live specification verification and cross-checking compliance.
- **Synthetic Edge-Case Suite (`tests/synthetic/`):** 25 synthetic geometric inputs generated programmatically by the team (`tests/generate_synthetic.py`), containing zero personal or proprietary data.

## 5. Academic Algorithm References (Cited, Clean-Room Implemented)
- Gardeyn, J., Vanden Berghe, G., & Wauters, T. (2025). *An open-source heuristic to reboot 2D nesting research (Sparrow)*. arXiv:2509.13329.
- Umetani, S., et al. (2009). *Solving the irregular strip packing problem via guided local search for overlap minimization*. ITOR, 16(6), 661–683.
- Bennell, J. A., & Oliveira, J. F. (2008). *The geometry of nesting problems: A tutorial*. EJOR, 184(2), 397–415.
