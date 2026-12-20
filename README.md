# MarkerFlow — IT HACKATHON 2026 (Fabric Cutting Layout Optimizer)

Hệ thống lập sơ đồ cắt vải tối ưu (2D Irregular Nesting — Multiple Identical Sets) cho cuộc thi **IT HACKATHON 2026**.

## Kiến trúc hệ thống

| Thư mục | Nhánh phát triển | Vai trò |
| :--- | :--- | :--- |
| `core/` | `feat/core-solver-quan` | Core Optimization Engine (C++20 + OpenMP), thuật toán lai 4 tầng (`build/solver.exe` / `build/solver`) |
| `checker/` | `feat/checker-bench-thien` | Exact Geometry Vector Checker (Python & C++20 chuẩn IEEE-754 `double`, $\varepsilon = 10^{-6}\text{ mm}$) & SVG Exporter |
| `tests/` | `feat/checker-bench-thien` | Unit tests cho Checker + 25 Synthetic Edge-Case Tests (hình tròn, đa giác lõm, 256 đỉnh, $n=0$) |
| `benchmark/` | `feat/checker-bench-thien` | EDA 1.000 bộ `train/` & Benchmark Harness tự động |
| `docs/` | `feat/checker-bench-thien` | Báo cáo kỹ thuật, tài liệu kiểm chứng BTC Checker & kịch bản Demo |
| `web/` | `feat/web-ui-nhan` | **MarkerFlow Studio** — Full-Stack Web UI (FastAPI + Industrial CAD Canvas 60fps offline) |

> `data/` (bản clone của `https://github.com/miqua2308/ITHackathon.git`) và `build/` (binary biên dịch) chỉ lưu cục bộ và bị chặn trong `.gitignore`.

## Giao ước Tích hợp (Integration Contract)

- **Core Solver CLI:**
  ```text
  build/solver --input <in.json> --output <out.json> [--time-limit <sec>] [--threads <N>] [--seed <S>] [--strategy <auto|fast|block|gls>] [--progress-jsonl <path>]
  ```
- **Exact Checker CLI / Python API:**
  ```text
  python checker/exact_checker.py --input <in.json> --output <out.json> --json
  ```
  Python import: `from checker.exact_checker import check_solution` và `from checker.svg_export import export_svg`.
- **Web Studio (chạy 1 lệnh offline):**
  ```powershell
  .\web\start.ps1
  ```

## Quy tắc Git

- Tuyệt đối không commit `data/`, `build/`, `node_modules/`, `.venv/`, `__pycache__/`.
- Mỗi thành viên chỉ thao tác trên thư mục sở hữu và push lên nhánh riêng tương ứng để tránh merge conflict.
