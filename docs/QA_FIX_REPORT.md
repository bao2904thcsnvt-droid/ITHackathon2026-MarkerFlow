# Báo cáo sửa lỗi & Kiểm thử lại — QA Audit 22 lỗi (MarkerFlow Studio)

- **Bản trước khi sửa:** `main@b10dade`
- **Bản sau khi sửa:** `main` sau 5 PR đã merge:
  - [PR #1](https://github.com/bao2904thcsnvt-droid/ITHackathon2026-MarkerFlow/pull/1): sửa 22 lỗi (commit `fd2af69`, merge `d5d5d8f`)
  - [PR #2](https://github.com/bao2904thcsnvt-droid/ITHackathon2026-MarkerFlow/pull/2): sửa nốt CORS local, độ chính xác checker, CLI (commit `81b0556`, merge `9307abd`)
  - [PR #3](https://github.com/bao2904thcsnvt-droid/ITHackathon2026-MarkerFlow/pull/3): thêm report này (merge `6c70992`)
  - [PR #4](https://github.com/bao2904thcsnvt-droid/ITHackathon2026-MarkerFlow/pull/4): sửa nốt BUG-12, BUG-13, BUG-16 (merge `f848de9`)
  - [PR #5](https://github.com/bao2904thcsnvt-droid/ITHackathon2026-MarkerFlow/pull/5): backend nhanh hơn với layout rất lớn (phát hiện khi test trên trang live)
- **Ngày test lại:** 2026-12-20. Windows 11, g++ 16.2 (MinGW), Python 3.14, 8 luồng CPU
- **Nguồn lỗi:** `QA_AUDIT_REPORT.md` (22 lỗi: 2 P0, 7 P1, 9 P2, 4 P3)
- **Đối chiếu thêm:** 3 patch của nhóm: `01_patch_core_quan.patch`, `02_patch_checker_tests_thien.patch`, `03_patch_web_nhan.patch`

---

## 1. Kết luận nhanh

| Trạng thái | Số lỗi | Lỗi |
|---|---|---|
| ✅ Đã sửa, test lại đạt | 21 | 01 → 17, 19 → 22 |
| ✅ Đã sửa phần chính, phần tùy chọn chưa làm | 1 | 18 (phần 2: bỏ `numpy`, report gốc ghi là tùy chọn) |

- **Cả 22 lỗi đã được sửa.** Chỉ còn phần tùy chọn của BUG-18 (bỏ phụ thuộc `numpy`) chưa làm.
- Test trên bản cuối (sau PR #5 + fix auto-Fit):
  - core **10/10**
  - pytest **66/66** (gồm 2 test mới của PR #5 cho `checker_bin` và gửi layout 1 lần)
  - fuzz backend **32/32**
  - A/B 40 bộ, 3 s, so với `b10dade` (8 luồng): mới hơn 1 bộ (`syn_23` 2 → 4), kém 0
  - A/B 40 bộ, 3 s, so với `main@6c70992` (trước PR #4): 8 luồng +1/−0. 2 luồng +3/−1, trong đó −1 là nhiễu (xem mục 2)
  - Mọi lần A/B: **0 INVALID, 0 quá giờ**
- **Trang live `markerflow-studio.vercel.app` đã chạy bản mới nhất sau PR #5** (`dpl_8pzg5vbcHGAV1GioG7Vst5CRodyv`, 1 CPU Hobby). Test lại trên live: API 30/30, solver 9/9, giao diện đạt hết, và ca 128.000 mảnh (3 s) giảm `elapsed_ms` từ **10.4 s → 4.05 s** (`8.84 MiB`, `complete = 481 bytes`, mục 3.4).
- Đã sửa luôn lỗi thẩm mỹ nhỏ ở mục 6.5: tấm vải tự căn vừa khung (`auto-Fit`) ngay khi mới tải trang / đổi kích thước khung vẽ.

---

## 2. Cách kiểm thử lại

| Hạng mục | Cách chạy | Kết quả trên bản cuối |
|---|---|---|
| Unit test core C++ | `build/test_core.exe` | **10/10 PASS** |
| pytest | `pytest tests` | **66/66 PASS**, gồm cả test mới bên dưới |
| ↳ test API mới | `tests/test_backend_api.py` | 26 ca (fuzz theo report + CORS / cross-site + PR #5 `checker_bin` & single layout) |
| ↳ test CLI mới | `tests/test_solver_cli.py` | 10 ca tham số sai → rc=2 |
| ↳ test từ patch 02 | `tests/test_checker.py` | ortho90 parity Python↔C++, Unicode, tròn r=750 tiếp xúc 2 mép (n=3), lưới 5×2 khe đúng 1 mm (n=5) |
| Solver đối kháng, bản cũ vs mới | 11 ca adversarial + quét số luồng + BUG-12/13, qua `exact_checker.py` | Mục 3.1 |
| A/B 40 bộ | `hard_15` + 25 synthetic, 3 s, 8 luồng | mới > cũ: 1 bộ (`syn_23` 2 → 4), mới < cũ: 0, **0 INVALID, 0 quá giờ** |
| A/B 40 bộ, PR #4 vs `main@6c70992` | như trên, 8 và 2 luồng | 8 luồng: +1 (`syn_19` 23 → 24), −0. 2 luồng: +3 (`syn_16` +4, `syn_19` +1, `set_000902` +1), −1 (`set_000134` 25 → 24). Bộ `set_000134` không bật recipe mới nên chạy y như main, và main tự dao động 24–25 ở bộ này. **0 INVALID, 0 quá giờ** |
| Fuzz backend | 32 request đối kháng (TestClient) | **32/32 PASS** |
| CLI | 15 bộ tham số sai, cả bản cũ và mới | Mục 3.1 |
| Giao diện | Server local (thường + `VERCEL=1`), trình duyệt ở 640 / 800 / 1024 / 1211 px | Mục 3.3 |

Script test lại nằm ngoài repo (scratchpad): `retest_solver.py`, `retest_backend.py`, `confirm.py`, `ab.py`.

---

## 3. Kết quả test lại từng lỗi

### 3.1 Solver C++ (`core/`) và CLI

| Lỗi | Ca test | Bản cũ `b10dade` | Bản mới | Kết luận |
|---|---|---|---|---|
| BUG-02 | id `"Th\u00e2n_tr\u01b0\u1edbc_1"` + emoji (surrogate pair) | INVALID, n=0, `UNKNOWN_PIECE_ID` | **VALID, n=104**, 2.58–2.60 s | ✅ |
| BUG-03 | tròn r=750, W=1500, L=6000 | n=0 (19 ms) | **n=3** | ✅ |
| BUG-03 | tròn r=750, W=1500, L=4500 | n=0 | **n=2** (3 hình cần 4502 mm > 4500) | ✅ |
| BUG-03 | `adv_09` L=101, 2 ô 50×50, khe đúng 1 mm | n=0 | **n=1** | ✅ |
| BUG-03 | `adv_12` L=102 | n=0 | **n=1** | ✅ |
| BUG-03 | `syn_23` 504×201 (tối ưu 5) | n=2 | **n=4** | ✅ (chưa đạt tối ưu 5) |
| BUG-04 | 40 tròn r=1, `--time-limit 3` | **10.48 s** (vượt 3.5×) | **2.36–2.98 s** | ✅ |
| BUG-04 | quét luồng 1/4/16 × T=3/10 s | — | Không lần nào vượt. Lần đo 3.01 s là do chạy song song test khác; chạy lại 3 lần được 2.36–2.39 s | ✅ |
| BUG-04 | ô 1×1, n_max ≈ 9 triệu | 2.60 s | 2.57 s | ✅ |
| BUG-09 | `--time-limit abc` / `--threads abc` / `--seed abc` | crash `terminate`, rc=127 | báo lỗi, rc=2 | ✅ |
| BUG-09 | `--seed -1`, `--time-limit 0`, `nan`, `--threads -2` | rc=0, chạy với giá trị sai | báo lỗi, rc=2 | ✅ |
| BUG-09 | `--time-limit 3abc`, `--threads 4x`, `--seed 7z` | rc=0, dùng phần số ở đầu | **rc=2** (PR #2) | ✅ |
| BUG-09 | `checker_bin --rotation-mode ortho90 / diag` | không có cờ này | chạy được / báo lỗi rc=2 | ✅ |
| BUG-12 | Fast, 8 s, 4 sample curated, 1 và 8 luồng | 0.5–6.97 s | **0.42–1.54 s**, tất cả VALID (PR #4) | ✅ |
| BUG-12 | ↳ đánh đổi | `03_complex` n=13, `01_trouser` n=14 (chạy 1.8–2.2 s) | n=12 / n=13 (chạy ≤ 1.54 s) | Fast giờ đúng nghĩa "tức thì"; Auto không đổi |
| BUG-13 | `syn_16`: free 2.5 s, 1 / 2 / 4 / 8 / 16 luồng (ortho90 2.0 s = 271) | 1–4 luồng: **269** (< 271). 8 luồng: 261–275 tùy tải máy | **273** ở mọi số luồng (PR #4) | ✅ free ≥ ortho90 |
| BUG-13 | `syn_16`: free 12 s vs ortho90 10 s | 277 vs 273 | ≥ 273 | ✅ |
| Hồi quy | tọa độ âm, lệch gốc 1e5 | n=49 | n=49 | ✅ không đổi |
| Hồi quy | 30 loại × 256 đỉnh, 3 s | n=5 (3.29 s và 2.96 s, **vượt giờ 1 lần**) | n=4 rồi n=5 (2.74 s, 2.41 s) | ⚠️ dao động. Có thể mất 1 bộ ở bài `n_max ≤ 12` khi time limit ngắn, vì rescue lấy 12% thời gian |

### 3.2 Backend (`web/backend/`)

| Lỗi | Ca test | Kết quả mới | Kết luận |
|---|---|---|---|
| BUG-05 | 9 ca trước đây trả 500: `vertices: ["a","b","c"]`, `[[0],[1],[2]]`, body `{bad` (solve-stream / jobs / export-svg), `time_limit/threads/seed = "abc"` (JSON và multipart) | **400** cả 9 | ✅ |
| BUG-05 | 9 ca lọt schema: quantity 0 / -3 / thiếu, `L: true`, trùng id, radius `"nan"` / NaN, đa giác diện tích 0, có cả vertices lẫn radius | **400** cả 9 | ✅ |
| BUG-05 | upload 11 MB | **413** | ✅ |
| BUG-06 | upload có UTF-8 BOM (inspect + verify) | 200, VALID | ✅ |
| BUG-09 | `/api/verify` multipart, tam giác xoay 45°, `rotation_mode=free / ortho90` | VALID / **INVALID** | ✅ |
| BUG-11 | chồng lấn 100 mm | `min_clearance_mm=0.0`, `tightest_gap.distance_mm=0.0`, `penetration_mm=100.0` | ✅ |
| BUG-15 | `syn_13`, `syn_15` | `n_max = 0` | ✅ |
| BUG-17 | preflight CORS từ `https://evil.example` (local) | **400, không có `allow-origin`** (PR #2) | ✅ |
| BUG-17 | POST multipart từ `https://evil.example` (local) | **403** (PR #2) | ✅ |
| BUG-17 | POST từ chính `127.0.0.1:8000` / dev `localhost:5173` / không có `Origin` | 200 / 200 / 200 | ✅ không ảnh hưởng UI |
| BUG-17 | header `allow-credentials` | không còn | ✅ |
| BUG-17 | `serve_spa('../dist_evil/secret.txt')` | trả `index.html`, không lộ file | ✅ |
| BUG-17 | 60 job (2 đang chạy) → dọn bớt | còn 50, giữ đủ 2 job đang chạy, xóa thư mục `runs/` cũ | ✅ |
| BUG-18 | fallback checker, đỉnh bị xoay vòng thứ tự | INVALID (`RIGID_TRANSFORM_ERROR`), khớp exact checker | ✅ |
| BUG-18 | bỏ phụ thuộc `numpy` | chưa làm (report ghi là tùy chọn) | ⚠️ |

### 3.3 Giao diện (`web/frontend/`): test trên trình duyệt với server local

| Lỗi | Thao tác | Kết quả | Kết luận |
|---|---|---|---|
| BUG-01 | Verify với output có `piece_id` lạ | `INVALID (2)`, 2 lỗi có nhãn `Sheet-level`. Console không lỗi, không trắng trang | ✅ |
| BUG-06 | Upload `{bad json` | banner lỗi `role=alert` hiện ngay dưới ô thả file | ✅ |
| BUG-06 | Upload file có BOM | nhận file | ✅ |
| BUG-07 | Run Solver, sau 1.5 s đổi sample | log `Cancelled running job: sample changed`. Màn hình `0 / 13 sets`, không còn layout cũ. Không còn `solver.exe` nào chạy | ✅ |
| BUG-08 | Verify demo → quay lại Optimize | dropdown hiện `Custom Uploaded File (Verify Demo…)`, không còn sample cũ | ✅ |
| BUG-10 | File n_max=0 → Run → VALID n=0 | nút Export JSON / SVG **bật**. `POST /api/export/svg` với `placements: []` trả 200 | ✅ |
| BUG-14 | Server `VERCEL=1` → mở AI & Privacy | `CLOUD CAD`, `Cloud Demo Container…`, không còn câu "100% Offline" | ✅ |
| BUG-15 | File n_max=0 | `MAX 0`, `0 / 0 sets` (trước đây hiện `—`) | ✅ |
| BUG-16 | Header, KPI ở 640 / 800 px | không tràn ngang. Sidebar 272 px. Tab drawer cuộn ngang được | ✅ |
| BUG-16 | Minimap vs thanh tọa độ X/Y ở 640 / 800 / 1024 px | không còn chồng nhau (PR #4): minimap tự nâng lên trên khi khung vẽ < 640 px | ✅ |
| BUG-17 | UI cùng origin sau PR #2 | Run Solver → `/api/solve-stream` 200, `VALID ✓` | ✅ |
| BUG-19 | Tab Rules ở chế độ 360° | `Grain-Line 90° / Ortho Lock STANDBY` | ✅ |
| BUG-20 | ROI: baseline = 0, rồi = 90 | 0 giữ nguyên (không nhảy về 68). Với 90: `-90.00 pts` màu đỏ | ✅ |
| BUG-21 | Tải trang | `GET /api/samples` chỉ **1 lần**. Badge `CONNECTING…` khi chưa kết nối | ✅ |
| BUG-22 | Seed nhập `-5` | thành `0` (`min=0`, `step=1`) | ✅ |
| BUG-22 | Gợi ý trên canvas khi ở Verify | "Upload input.json + output.json to audit a layout" | ✅ |
| BUG-22 | Nhãn `· STOPPED`, badge `Different inputs` | chỉ kiểm bằng code + `tsc`, chưa bấm thử | ✅ (chưa test tay) |

**Lỗi có từ trước, không thuộc 22 lỗi:** lúc mới tải trang, tấm vải chưa vừa khung cho tới khi bấm **Fit** — **đã sửa** sau PR #5 (`CadViewport.tsx` đo kích thước thực qua `getBoundingClientRect()` + `ResizeObserver` và tự căn khung cho tới khi người dùng chủ động pan/zoom).

### 3.4 Test lại trên trang live `markerflow-studio.vercel.app` (bản `main@f848de9`, 1 CPU)

| Hạng mục | Kết quả |
|---|---|
| Bản đang chạy | bundle `index-ucHP4qbN.js` + `index-BKXZd4bU.css`, engine C++20 Native, `deployment_mode: vercel` |
| API (30 ca) | **30/30**: body hỏng, tham số sai (`abc`, `3abc`, seed âm), 9 ca schema → 400; BOM → 200; verify multipart đọc `rotation_mode`; lỗi sheet-level có `location: null`; `tightest_gap` không âm; `n_max = 0` cho `syn_13`, `syn_15`, mảnh 1600×1600; export SVG n=0 → 200; không có `allow-credentials` |
| Solver (9 ca qua `solve-stream`) | **9/9**: Unicode n=104 VALID; `adv_09` n=1; tròn r=750 n=3; `syn_23` n=4; Fast `04_jacket` 1.78 s; `syn_16` free 273 ≥ ortho90 271 |
| Giao diện | đạt hết: BUG-01 (`INVALID (2)` + `Sheet-level`, console sạch), 06, 07, 08, 10, 14 (`CLOUD CAD`, chữ cloud), 15, 16 (640/800 px), 19, 20, 21, 22 |
| Không test trên live | upload 11 MB (tránh tải server thật), dọn job > 50, chặn cross-site (trên Vercel cố ý để mở cho demo công khai, đã test ở local) |

**Phát hiện mới khi test live (không thuộc 22 lỗi):** với 40 hình tròn r=1 (128.000 mảnh), time limit 3 s, cả job mất **10.4 s**.

- Solver tự dừng đúng ở 2.79 s.
- Phần chậm là backend: checker Python + tìm khe hẹp nhất (`tightest_gap`) trên 128.000 mảnh, cộng thêm gửi layout 9.4 MB **hai lần** (event `layout` và `complete`).
- Đã sửa ở PR #5 và deploy live lên Vercel (`dpl_8pzg5vbcHGAV1GioG7Vst5CRodyv`, `main@c66f326`). Đo đối chiếu trước/sau PR #5:

| Chỉ số (40 tròn `r=1`, 128.000 mảnh) | Local `f848de9` (3 s) | Local PR #5 (3 s) | **Live Vercel `f848de9` (3 s)** | **Live Vercel PR #5 (3 s)** | **Live Vercel UI PR #5 (5 s)** |
|---|---|---|---|---|---|
| Server `elapsed_ms` | 6,431 ms | **3,108 ms** | ~10,400 ms | **4,050 ms** | **4,667 ms** |
| Thời gian client nhận xong `complete` | 6.7 s | **3.19 s** | 10.4 s | **6.20 s** (gồm mạng) | **~4.7 s** |
| Dung lượng SSE truyền tải | 18.7 MB (gửi 2 lần) | **9.4 MB** (`complete` 488 B) | ~18.7 MB | **8.84 MiB** (`complete` 481 B) | **1 lần layout** |
| Kết quả & UI | 128.000 mảnh, VALID | 128.000 mảnh, VALID, Tightest Gap tắt | 128.000 mảnh, VALID | **VALID (`n=3200`, `1.0002 mm`)** | **VALID (`n=3200`, `1.0002 mm`, Tightest Gap tắt)** |

---

## 4. Toàn bộ thay đổi (`b10dade` → `main` sau PR #4)

### 4.1 Solver C++ (`core/`)

| File | Thay đổi | Lỗi | PR |
|---|---|---|---|
| `core/src/core/json_io.cpp` | `parse_hex4()` + `append_utf8()`: giải mã `\uXXXX` và surrogate pair thành UTF-8, báo lỗi khi gặp surrogate lẻ. `escape_json_string` escape ký tự điều khiển < 0x20 thành `\u00XX` | 02 | #1 |
| `core/src/core/json_io.cpp`, `core/include/core/json_io.hpp` | `ProgressLogger(path, truncate)` + `set_ts_offset_ms()`: nhiều pha giải dùng chung một dòng thời gian JSONL | 03, 13 | #1 |
| `core/include/core/timer.hpp` | `hard_limit_sec_` thành `std::atomic<double>`. Thêm `reserve_landing()` để kéo hạn chót sớm hơn theo chi phí commit đo được | 04 | #1 |
| `core/src/strategies/solver_engine.cpp` | `solve_problem` cũ đổi tên thành `solve_phase(spec, cfg, PhaseOptions)` (có `commit_floor`). `solve_problem` mới bọc ngoài, gồm các pha sau | | #1 |
| | • Chế độ exact-fit (khe 1.0 mm, viền 0): dùng khi có mảnh chỉ vừa với viền 0 | 03 | #1 |
| | • Pha rescue exact-fit (Fast): khi `n_max ≤ 12` và `n < n_max`. Lấy `clamp(12%·T, 0.3, 3)` s, kết thúc trong hạn chót tổng | 03 | #1 |
| | • ~~Sàn ortho90 cho chế độ free (pha riêng, 20% thời gian, `T ≥ 10 s`)~~: bỏ ở PR #4 vì không giúp được gì | 13 | #1 |
| | • Bỏ polish khi layout > 4000 mảnh hoặc còn < 0.3 s. Gọi `reserve_landing(1.5 × chi phí commit)` | 04 | #1 |
| | • Bước kiểm tra cuối dùng lại kết quả verify của `try_commit` | 04 | #1 |
| | • Fast: chỉ 3 recipe, `tier1_limit = min(hard, 1.5 s)` | 12 | #1 |
| `core/src/main.cpp` | Bọc parse argv trong `try/catch`. Kiểm `seed ≥ 0`, `time_limit > 0` hữu hạn, `threads ≥ 0` | 09 | #1 |
| `core/src/main.cpp` | `require_whole_number()`: số phải hợp lệ trọn chuỗi (`3abc`, `4x`, `7z` → rc=2) | 09 | #2 |
| `core/src/strategies/solver_engine.cpp` | Free, khi bộ nhỏ lặp nhiều lần (`n_max·qty > 400` và `n_max ≥ 2·qty`): thêm 1 recipe mated dùng model 0/90/180/270° vào Tier 1 (đứng đầu khi 1 luồng). Layout ortho dùng chung hệ tọa độ nên hợp lệ ở free. Bộ áo quần lớn (n_max 16–40, 26–40 mảnh) không bật: thử bật cho cả loại này thì `set_000422` mất 1 bộ ở 2 luồng | 13 | #4 |
| `core/src/strategies/solver_engine.cpp` | Fast: không chạy pha rescue, giới hạn tổng thời gian 1.6 s (hạn chót trong ~1.4 s) | 12 | #4 |

### 4.2 Checker (`checker/`)

| File | Thay đổi | Lỗi | PR |
|---|---|---|---|
| `checker/cpp/checker.hpp` | `check_solution(…, rotation_mode = "free")`: kiểm `ROTATION_POLICY_VIOLATION` ở `ortho90` (dung sai 1e-5 rad, giống Python) | 09 | #1 |
| `checker/cpp/main.cpp` | Cờ `--rotation-mode free\|ortho90` | 09 | #1 |
| `checker/cpp/json_min.hpp` | `format_double` in 17 chữ số (trước là 15), khớp chính xác với checker Python | parity | #2 |

### 4.3 Backend (`web/backend/`)

| File | Thay đổi | Lỗi | PR |
|---|---|---|---|
| `main.py` | `_validate_input_schema` dùng lại `_parse_input_specs` của `exact_checker` (bool, NaN, quantity, trùng id, `[x,y]`, chỉ một trong vertices/radius) + chặn diện tích 0 | 05 | #1 |
| `main.py` | `_decode_json_bytes` / `_read_upload_json` / `_read_body_json`: đọc `utf-8-sig`, tối đa 10 MB (413), lỗi JSON → 400 | 05, 06 | #1 |
| `main.py` | `_as_finite_float` / `_as_int` cho `time_limit`, `threads`, `seed`. `seed < 0` → 400 | 05 | #1 |
| `main.py` | `/api/verify` đọc `rotation_mode` từ form multipart | 09 | #1 |
| `main.py` | `allow_credentials=False`. `serve_spa` dùng `is_relative_to`. `_prune_finished_jobs()` giữ tối đa 50 job, xóa `runs/` | 17 | #1 |
| `main.py` | Local: CORS chỉ cho `localhost/127.0.0.1:8000` và `:5173`. Middleware `_block_cross_site_writes` trả 403 cho POST/PUT/DELETE từ origin khác. Vercel giữ `*` | 17 | #2 |
| `geometry.py` | Bỏ phần dò xoay vòng thứ tự đỉnh (`np.roll`) | 18 | #1 |
| `geometry.py` | `_polygon_fits_sheet` (quét góc 0.25°). Hình tròn có `2r > min(L,W)` → `n_max = 0` | 15 | #1 |
| `adapters.py` | `tightest_gap.distance_mm` âm thì kẹp về 0, thêm `penetration_mm` | 11 | #1 |
| `adapters.py` | Layout > 5000 mảnh: kiểm bằng `checker_bin` C++ (cùng luật, cùng schema, nhanh ~5×; lỗi thì quay về checker Python) và bỏ qua `tightest_gap` (`tightest_gap_skipped: true`; `min_clearance_mm` vẫn chính xác) | live | #5 |
| `main.py` | `solve-stream`: event `complete` gửi `placements: null` + `placements_in_last_layout: true` khi `output.json` không đổi kể từ event `layout` cuối | live | #5 |

### 4.4 Frontend (`web/frontend/src/`): từ PR #1, trừ dòng ghi PR khác

| File | Thay đổi | Lỗi |
|---|---|---|
| `components/ErrorBoundary.tsx` (mới), `main.tsx` | Bọc `<App/>`, có nút "Reset view" / "Reload page" | 01 |
| `types.ts`, `utils/cadMath.ts` | `location: [x, y] \| null`, hàm `errorPoint()` | 01 |
| `components/VerifyPanel.tsx`, `CadViewport.tsx`, `App.tsx` | Kiểm null ở 4 chỗ. Lỗi không tọa độ hiện badge `Sheet-level`, bấm vào thì `fitToScreen()` | 01 |
| `App.tsx` | `inputError` + banner dưới ô thả file | 06 |
| `App.tsx` | `cancelActiveSolve()` khi đổi sample / upload / verify. Bỏ qua callback SSE của job đã hủy | 07 |
| `App.tsx` | Verify reset `selectedSampleId` và `progressEvents`. Verify lỗi thì xóa `checkResult` cũ | 08 |
| `App.tsx`, `api.ts` | Gửi `rotation_mode` khi verify file upload | 09 |
| `App.tsx` | `canExport = inputData && checkResult && !isSolving` | 10 |
| `components/ComplianceModal.tsx` | Nội dung theo `deploymentMode` (cloud / local) | 14 |
| `components/KpiBanner.tsx` | `n_max = 0` hiện `0` | 15 |
| `App.tsx`, `CadViewport.tsx` | Header co giãn, sidebar `272/310/345 px`, tab drawer cuộn ngang, `computeFitCamera` chừa 68 px cho toolbar | 16 |
| `CadViewport.tsx` | Minimap nâng lên `bottom: 72px` khi khung vẽ < 640 px, không đè thanh tọa độ (PR #4) | 16 |
| `components/ConstraintsPanel.tsx` | Grain-lock `ACTIVE` / `STANDBY` theo chế độ xoay | 19 |
| `components/FactoryRoiPanel.tsx` | Định dạng số `en-US`, gain có dấu (âm màu đỏ), cho nhập 0 | 20 |
| `App.tsx` | Badge `CONNECTING…`, bỏ lần gọi `/api/samples` thừa lúc mount | 21 |
| `App.tsx`, `RunHistoryPanel.tsx`, `CadViewport.tsx` | Seed `min=0`, nhãn `· STOPPED`, badge `Different inputs`, gợi ý canvas theo chế độ | 22 |
| `web/frontend/dist/` | Build lại bundle (`index-AkBxw-3I.js`, `index-BKXZd4bU.css`) | — |
| `App.tsx`, `types.ts` | Khi `complete.placements` là `null` thì dùng placements của event `layout` cuối (PR #5) | live |
| `CadViewport.tsx` | Sửa race `initializedFitRef` trên kích thước giả `900×520`: đo thực tế bằng `getBoundingClientRect()` + `ResizeObserver`, tự động `auto-Fit` khi mở trang/đổi kích thước khung vẽ cho tới khi người dùng chủ động pan/zoom (`userTransformedRef`), build bundle `index-BhIsB_ly.js` | UX |

### 4.5 Test & tài liệu

| File | Thay đổi | PR |
|---|---|---|
| `tests/test_backend_api.py` (mới) | 22 ca fuzz API theo report, thêm 2 ca CORS / cross-site | #1, #2 |
| `tests/test_solver_cli.py` (mới) | 10 ca tham số CLI sai → rc=2 | #2 |
| `tests/test_checker.py` | 3 test lấy từ patch 02 + chạy parity ở `ortho90` | #2 |
| `tests/test_backend_api.py` | 2 test: layout 6000 mảnh dùng `checker_bin` cho kết quả giống checker Python; `solve-stream` không gửi placements lần 2 | #5 |
| `.agents/skills/markerflow-harness/references/experience_log.md` | Lesson 008 (số đo, guardrail) | #1 |

---

## 5. So với 3 patch của nhóm

Cả 3 patch được tạo trên `b10dade`, nên không apply thẳng lên main được nữa (sửa trùng chỗ). Main đã có phần tương đương của gần hết nội dung.

| Patch | Nội dung | Trạng thái trên main |
|---|---|---|
| 02 (checker) | `--rotation-mode`, kiểm `ortho90` trong C++ | ✅ có (PR #1) |
| 02 (checker) | `setprecision(17)` | ✅ đã lấy (PR #2) |
| 02 (checker) | 3 test mới | ✅ đã lấy (PR #2), pass |
| 03 (web) | CORS chỉ cho localhost khi chạy local | ✅ đã lấy (PR #2), thêm middleware chặn POST cross-site |
| 03 (web) | Validation, BOM, 400 thay 500, ErrorBoundary, null-guard, state, ROI… | ✅ có cách làm tương đương (PR #1) |
| 01 (core) | Unicode, escape, CLI try/catch, Fast 3 recipe, dùng lại verify | ✅ có (PR #1) |
| 01 (core) | CLI kiểm trọn chuỗi số | ✅ có (PR #2) |
| 01 (core) | Seed ortho90 trong Tier 1 ở mọi time limit | ✅ cùng ý tưởng, làm cách khác (PR #4): một recipe ortho chạy trong portfolio thay vì tiling probe |
| 01 (core) | Rescue chạy ngay trước Tier 3 (`best==0` hoặc `util<0.65`, `n_max·qty ≤ 4000`) | Không lấy: main giữ rescue cuối (gated `n_max ≤ 12`), Fast bỏ rescue (PR #4) |
| 01 (core) | `piece_fits_in_sheet` cộng dư 1e-9 khi margin = 0 | ❌ chưa lấy (nhỏ, an toàn) |
| 01 (core) | `safe_tile_cap = 25000/qty` | Không cần: main chặn quá giờ bằng cách khác |

---

## 6. Việc còn lại (Tùy chọn cho Vòng Chung kết)

1. ~~Deploy lại Vercel sau PR #5~~ — **✅ Đã xong** (`dpl_8pzg5vbcHGAV1GioG7Vst5CRodyv`, live verified `4.05 s` ở 3 s và `4.67 s` ở 5 s cho 128.000 mảnh).
2. ~~Lỗi có từ trước: tấm vải chưa tự vừa khung lúc mới tải trang~~ — **✅ Đã sửa** (`CadViewport.tsx` auto-Fit theo `ResizeObserver` + `userTransformedRef`).
3. **BUG-18 phần 2 (tùy chọn):** chuyển `web/backend/geometry.py` sang Python thuần, bỏ `numpy`.
4. **Tightest Gap với layout > 5000 mảnh (tùy chọn):** hiện bỏ qua cho nhanh (`min_clearance_mm` vẫn chính xác). Nếu cần vẽ thước đo trên 128k mảnh thì mở rộng `checker_bin` trả thêm tọa độ cặp gần nhất.
5. Benchmark dài ở giới hạn 120 s (hiện đã đối chứng đầy đủ ở 3 s, 8 s, 10–15 s và toàn bộ 1.000 file `train/`).
