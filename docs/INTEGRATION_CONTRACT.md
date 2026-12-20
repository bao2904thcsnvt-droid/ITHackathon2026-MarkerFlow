# Hợp đồng Tích hợp Hệ thống (`docs/INTEGRATION_CONTRACT.md`)

Tài liệu khóa cứng giao diện (API, CLI, JSON Schema, quy ước thư mục và Git) giữa 3 phân hệ của đội thi IT Hackathon 2026:
- **`core/`** — Core Optimization Solver (Quân)
- **`checker/`, `tests/`, `benchmark/`, `docs/`** — Verification, Benchmarking & Docs (Thiện)
- **`web/`** — Interactive Web UI & Visualization (Nhân)

---

## 1. Quy ước Git & Quyền sở hữu thư mục

| Thành viên | Nhánh làm việc | Thư mục sở hữu độc quyền | Không được phép |
|---|---|---|---|
| Quân | `feat/core-solver-quan` | `core/` | Không sửa `checker/`, `web/` |
| Thiện | `feat/checker-bench-thien` | `checker/`, `tests/`, `benchmark/`, `docs/` | Không sửa `core/`, `web/` |
| Nhân | `feat/web-ui-nhan` | `web/` | Không sửa `core/`, `checker/` |

**Quy tắc commit sạch:**
- **KHÔNG commit** các thư mục cục bộ: `data/`, `build/`, `.venv/`, `__pycache__/`, `.pytest_cache/`, `benchmark/runs/`.
- **KHÔNG commit đè `.gitignore`** từ nhánh tính năng (file `.gitignore` gốc do nhánh `main` quản lý; máy cá nhân dùng `.git/info/exclude`).
- Dữ liệu huấn luyện clone cục bộ tại `data/ITHackathon`:
  ```bash
  git clone https://github.com/miqua2308/ITHackathon.git data/ITHackathon
  ```

---

## 2. Hợp đồng Exact Vector Checker (`checker/`)

### 2.1 Python API (cho `web/` import trực tiếp)
Module: `checker/exact_checker.py` (100% pure Python stdlib, không yêu cầu thư viện ngoài).

```python
from checker.exact_checker import check_solution

result: dict = check_solution(input_data: dict, output_data: dict)
```

- `input_data`: JSON đầu vào theo đúng định dạng đề (`L`, `W`, `pieces`).
- `output_data`: JSON đầu ra theo đúng định dạng đề (`placements`).
- Giá trị trả về tuân thủ tuyệt đối **JSON Schema mục 2.3**.

### 2.2 CLI Python & C++20 Binary (giao diện giống nhau 100%)

- **Python CLI:**
  ```bash
  python checker/exact_checker.py --input <in.json> --output <out.json> --json
  ```
- **C++20 Binary (tốc độ millisecond cho benchmark hàng loạt):**
  - Build trên Windows (không cần CMake, dùng MSYS2 UCRT64 `g++`):
    ```powershell
    powershell -ExecutionPolicy Bypass -File .\checker\build.ps1
    ```
  - Build trên Linux/macOS:
    ```bash
    bash checker/build.sh
    ```
  - Build bằng CMake (nếu máy có CMake):
    ```bash
    cmake -S checker -B build/cmake && cmake --build build/cmake --config Release
    ```
  - Chạy CLI:
    ```bash
    ./build/checker_bin --input <in.json> --output <out.json> --json
    ```
- **Exit codes chuẩn:**
  - `0`: Lời giải hợp lệ (`valid == true`).
  - `1`: Lời giải không hợp lệ (`valid == false`), JSON kết quả vẫn in chuẩn ra `stdout`.
  - `2`: Lỗi đọc file / sai tham số CLI / lỗi cú pháp JSON đầu vào.

### 2.3 JSON Schema đầu ra (KHÓA CỨNG)

```json
{
  "valid": true,
  "n": 18,
  "raw_set_count": 18,
  "invalid_set_ids": [],
  "fabric_area": 9000000.0,
  "set_area": 430831.5472,
  "waste_area": 1245032.15,
  "utilization": 0.861663,
  "min_clearance_mm": 1.00031,
  "max_rigid_error_mm": 0.00000004,
  "errors": [
    {
      "code": "CLEARANCE_VIOLATION",
      "set_ids": [1, 2],
      "piece_indices": [3, 14],
      "message": "Distance 0.982100 mm < 1.0 mm",
      "location": [1234.5, 456.7]
    }
  ]
}
```

**Quy tắc điểm số khi `valid == false` (khớp 100% web checker BTC):**
- `n = 0`
- `waste_area = fabric_area`
- `utilization = 0.0`
- `raw_set_count`, `invalid_set_ids`, `min_clearance_mm`, `max_rigid_error_mm`, và `errors[]` vẫn được điền đầy đủ để Web UI hiển thị lỗi trực quan.
- Khi có ít hơn 2 mảnh hợp lệ, `min_clearance_mm` là `null`.

**Danh mục mã lỗi chuẩn (`errors[].code`):**

| Mã lỗi | Ý nghĩa | `location` |
|---|---|---|
| `INVALID_SCHEMA` | Thiếu `placements`, phần tử không phải object, hoặc `set_id` không phải số nguyên | `null` |
| `UNKNOWN_PIECE_ID` | `piece_id` không tồn tại trong file input | `null` |
| `GEOMETRY_TYPE_MISMATCH` | Đa giác gửi `center` hoặc hình tròn gửi `vertices` | `null` |
| `VERTEX_COUNT_MISMATCH` | Số đỉnh nộp khác số đỉnh đầu vào | `null` |
| `INVALID_COORDINATES` | Tọa độ thiếu phần tử, không phải số hoặc NaN/Inf | `null` |
| `INCOMPLETE_SET` | Bộ `set_id` thiếu hoặc thừa số lượng mảnh (`quantity`) | `null` |
| `RIGID_TRANSFORM_VIOLATION` | Sai lệch sau khớp xoay+dời $> 10^{-6}\text{ mm}$ (lật gương, đổi tỉ lệ, sai thứ tự đỉnh) | `[x, y]` đỉnh lệch lớn nhất |
| `OUT_OF_BOUNDS` | Bản khớp vượt ra ngoài $[-\varepsilon, L+\varepsilon] \times [-\varepsilon, W+\varepsilon]$ | `[x, y]` điểm vượt biên lớn nhất |
| `CLEARANCE_VIOLATION` | Khoảng cách Euclid giữa 2 bản khớp $< 1.0 - \varepsilon\text{ mm}$ | `[x, y]` điểm giao/trung điểm gần nhất |

---

## 3. Hợp đồng SVG Exporter (`checker/svg_export.py`)

Dành cho `web/` gọi trực tiếp hoặc xuất báo cáo:

```python
from checker.svg_export import export_svg

svg_string: str = export_svg(
    input_data: dict,
    output_data: dict,
    color_mode: str = "set",     # "set" (theo set_id) | "piece" (theo piece_id)
    show_grid: bool = True,      # lưới tọa độ và thước mm
    show_clearance: bool = False # vẽ vòng biên khe cắt 1.0 mm
) -> str
```

- **Quy đổi hệ trục bắt buộc:** Tọa độ đề $(x, y)$ (trục $y$ hướng lên) ánh xạ sang SVG $(x, W - y)$ (trục $y$ hướng xuống).
- **Hình tròn nguyên bản:** Xuất bằng thẻ `<circle cx="..." cy="..." r="..." />`, tuyệt đối không đa giác hóa.
- **Tích hợp đánh dấu lỗi:** Tự động gọi `check_solution` để hiển thị trạng thái `VALID / INVALID`, thông số `n / WA / Utilization / Min Clearance` trên thanh tiêu đề và đánh dấu tâm chữ thập đỏ tại mọi `errors[].location`.

---

## 4. Hợp đồng Core Solver CLI (`core/` $\leftrightarrow$ `benchmark/` & `web/`)

Binary/script của Quân phải nhận đúng các tham số CLI sau:

```bash
solver \
  --input <in.json> \
  --output <out.json> \
  --time-limit <sec> \
  --threads <N> \
  --seed <S> \
  --strategy <auto|fast|block|gls> \
  --progress-jsonl <path>
```

**Định dạng dòng JSONL trong `--progress-jsonl` (để Web UI vẽ đồ thị hội tụ thời gian thực):**
```json
{"elapsed_sec": 0.42, "n": 14, "waste_area": 2968358.34, "utilization": 0.670182, "strategy": "block"}
{"elapsed_sec": 3.85, "n": 17, "waste_area": 1675863.70, "utilization": 0.813793, "strategy": "gls"}
```

**Chạy benchmark sau khi merge nhánh với Quân:**
```powershell
# 1. Kiểm tra trên 25 ca biên tổng hợp (bắt buộc pass 25/25)
C:\msys64\ucrt64\bin\python.exe benchmark\run_benchmark.py `
  --solver-cmd ".\build\solver.exe" `
  --subset tests\synthetic\manifest.json `
  --time-limit 30 --threads 4 --strategy auto --checker-mode both `
  --out-dir benchmark\runs\core_synthetic25

# 2. Benchmark chuẩn trên tập đại diện 50 bộ
C:\msys64\ucrt64\bin\python.exe benchmark\run_benchmark.py `
  --solver-cmd ".\build\solver.exe" `
  --subset benchmark\subsets\representative_50.json `
  --time-limit 120 --threads 4 --strategy auto --checker-mode cpp `
  --out-dir benchmark\runs\core_rep50

# 3. Benchmark trên 15 bộ khó nhất
C:\msys64\ucrt64\bin\python.exe benchmark\run_benchmark.py `
  --solver-cmd ".\build\solver.exe" `
  --subset benchmark\subsets\hard_15.json `
  --time-limit 120 --threads 4 --strategy auto --checker-mode cpp `
  --out-dir benchmark\runs\core_hard15

# 4. Tự động cập nhật bảng số liệu trong Báo cáo Kỹ thuật
C:\msys64\ucrt64\bin\python.exe benchmark\update_report_tables.py `
  --report docs\TECHNICAL_REPORT.md `
  --run "Mock Baseline (rep_50)=benchmark/runs/mock_rep50/summary.json" `
  --run "Core Solver (rep_50)=benchmark/runs/core_rep50/summary.json" `
  --run "Core Solver (hard_15)=benchmark/runs/core_hard15/summary.json" `
  --run "Core Solver (synthetic_25)=benchmark/runs/core_synthetic25/summary.json"
```
