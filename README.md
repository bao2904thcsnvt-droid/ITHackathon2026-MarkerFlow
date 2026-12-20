# MarkerFlow — IT HACKATHON 2026 (Fabric Cutting Layout Optimizer)

> **Live Demo (Vercel Production — C++20 Native Engine + Exact Checker):** https://markerflow-studio.vercel.app

Hệ thống lập sơ đồ cắt vải tối ưu (2D Irregular Nesting — Multiple Identical Sets) hoàn chỉnh cho Vòng loại **IT HACKATHON 2026** (sẵn sàng kế thừa mở rộng cho Vòng Chung kết).

## Kết quả Kiểm định Tổng lực (Đã tích hợp & Xác thực độc lập)

Toàn bộ kết quả dưới đây được đo trực tiếp sau khi merge cả 3 phân hệ, chấm chéo song song bằng **Exact Vector Checker (C++20 & Python chuẩn IEEE-754 `double`, $\varepsilon = 10^{-6}\text{ mm}$, all-or-nothing)** — đạt **`0` vi phạm, `0` timeout, `0` parity mismatch**:

| Bộ thử nghiệm | Cấu hình Solver | Hợp lệ | $\sum n / \sum n_{\max}$ | Mean Util (%) | Median Util (%) | Tổng $WA$ ($\text{mm}^2$) | Runtime TB |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| `representative_50` (Baseline AABB) | `mock_solver` | 50/50 | 505 / 1,117 | 44.57% | 44.85% | 249,413,135 | 0.14s |
| **`representative_50` (Core C++20)** | `auto`, 10s, 8T | **50/50 (100%)** | **919 / 1,117** | **79.75%** | **80.21%** | **91,124,056** | **8.71s** |
| `hard_15` (Baseline AABB) | `mock_solver` | 15/15 | 131 / 389 | 34.06% | 33.11% | 89,017,473 | 0.15s |
| **`hard_15` (Core C++20 — 90° Ortho)** | `auto`, `ortho90`, 15s, 8T | **15/15 (100%)** | **311 / 389** | **78.14%** | **78.57%** | **29,510,293** | **13.38s** |
| **`hard_15` (Core C++20 — 360° Free)** | `auto`, `free`, 15s, 8T | **15/15 (100%)** | **319 / 389** | **80.18%** | **81.15%** | **26,762,022** | **13.39s** |
| `synthetic_25` (Baseline AABB) | `mock_solver` | 25/25 | 433 / 772 | 41.58% | 42.52% | 109,044,634 | 0.12s |
| **`synthetic_25` (Core C++20)** | `auto`, 10s, 8T | **25/25 (100%)** | **603 / 772** | **65.05%** | **76.68%** | **62,900,337** | **7.95s** |
| **`train/` toàn bộ 1,000 file** | `fast`, 3s, 2T | **1,000/1,000 (100%)** | **17,764 bộ** | **77.03%** | **77.13%** | **2,067,188,997** | **2.62s** |

- **Khoảng cách cặp nhỏ nhất toàn cục (1,000 file):** `1.000200 mm` ($\ge 1.0\text{ mm}$).
- **Sai số khớp cứng lớn nhất toàn cục (1,000 file):** `1.01e-10 mm` (chặt hơn $10{,}000\times$ ngưỡng $\varepsilon = 10^{-6}\text{ mm}$).
- **Unit tests:** `10/10` Core C++20 tests PASS (bao gồm kiểm thử khóa góc `ortho90` vs `free`) + `28/28` Python/C++20 Exact Checker parity tests PASS.
- **Chế độ Xoay Kép (`--rotation-mode free|ortho90`):** Chuyển tức thì giữa `360° Liên tục` (đúng đặc tả đề thi, tối đa mật độ) và `90° Trực giao` (giữ hướng canh vải xưởng may + tương thích 100% trình `Import layout` trên trang demo BTC `https://it-hackathon-2026.vercel.app/`).
- **Hồ sơ Thi đấu & Tuân thủ Chuẩn Thể lệ (Điều 10–12, Tiêu chí 1–6):**
  - Báo cáo kỹ thuật: [`docs/TECHNICAL_REPORT.md`](docs/TECHNICAL_REPORT.md)
  - Khai báo AI & Bảo vệ dữ liệu (Luật AI 134/2025/QH15 & DLCN 91/2025/QH15): [`docs/AI_DISCLOSURE_AND_COMPLIANCE.md`](docs/AI_DISCLOSURE_AND_COMPLIANCE.md)
  - Giấy phép bên thứ ba: [`THIRD_PARTY_LICENSES.md`](THIRD_PARTY_LICENSES.md)
  - Dàn ý Slide 12 trang: [`docs/SLIDE_OUTLINE_12.md`](docs/SLIDE_OUTLINE_12.md)
  - Kịch bản Video Demo ≤ 3 phút & Demo Live 5 phút: [`docs/VIDEO_DEMO_SCRIPT_3MIN.md`](docs/VIDEO_DEMO_SCRIPT_3MIN.md), [`docs/DEMO_SCRIPT.md`](docs/DEMO_SCRIPT.md)

## Kiến trúc hệ thống

| Thư mục | Vai trò |
| :--- | :--- |
| `core/` | Core Optimization Engine (C++20 + OpenMP), thuật toán lai 4 tầng (`build/solver` / `build/solver.exe`) |
| `checker/` | Exact Geometry Vector Checker (Python & C++20 `build/checker_bin`) & SVG Exporter |
| `tests/` | 27 Unit Tests đối chiếu Python/C++20 + 25 Synthetic Edge-Case Tests (hình tròn, lõm sâu, 256 đỉnh, $n=0$) |
| `benchmark/` | EDA 1,000 file `train/`, Benchmark Harness tự động & script cập nhật báo cáo |
| `docs/` | Báo cáo kỹ thuật ([`TECHNICAL_REPORT.md`](docs/TECHNICAL_REPORT.md)), kiểm chứng BTC ([`CHECKER_VERIFICATION.md`](docs/CHECKER_VERIFICATION.md)), kịch bản Demo ([`DEMO_SCRIPT.md`](docs/DEMO_SCRIPT.md)) |
| `web/` | **MarkerFlow Studio** — Full-Stack Web UI (FastAPI + Industrial CAD Canvas 60fps offline 100%) |
| `.agents/` & `AGENTS.md` | Harness²-inspired workspace guardrails, optimization skill & persistent experience log |

## Hướng dẫn Build & Chạy nhanh

### 1. Build Core Solver & Exact Checker
- **Linux / WSL2 (khuyên dùng trên Windows có Smart App Control):**
  ```bash
  bash core/build.sh --tests
  bash checker/build.sh
  ./build/test_core
  pytest tests -v
  ```
- **Windows (PowerShell):**
  ```powershell
  powershell -ExecutionPolicy Bypass -File core\build.ps1 -Tests
  powershell -ExecutionPolicy Bypass -File checker\build.ps1
  ```

### 2. Chạy Core Solver CLI (Hỗ trợ cả 2 chế độ xoay `free` và `ortho90`)
```bash
# Chế độ 360° Liên tục (mặc định theo đề thi, mật độ cao nhất):
./build/solver --input data/ITHackathon/train/set_000000.json --output out.json --time-limit 30 --threads 8 --strategy auto --rotation-mode free

# Chế độ 90° Trực giao (giữ canh vải / import trực tiếp lên web demo BTC):
./build/solver --input data/ITHackathon/train/set_000918.json --output out_90.json --time-limit 15 --threads 8 --strategy auto --rotation-mode ortho90
```

### 3. Mở Web Demo MarkerFlow Studio
- **Live Cloud (Vercel Container + C++20 Native Solver):** https://markerflow-studio.vercel.app
- **100% Offline Local (`http://localhost:8000`):**
  - **Linux / WSL2:** `bash web/start.sh`
  - **Windows:** `powershell -ExecutionPolicy Bypass -File web\start.ps1`
