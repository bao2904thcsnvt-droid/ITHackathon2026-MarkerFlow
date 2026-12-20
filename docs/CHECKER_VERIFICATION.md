# Xác minh Checker Chính thức & Đối chiếu Chéo (`docs/CHECKER_VERIFICATION.md`)

Tài liệu này ghi nhận toàn bộ kết quả đối chiếu thực tế giữa:
1. Đặc tả trong đề thi chính thức (`02 - Đề thi IT Hackathon 2026.docx`).
2. Chương trình kiểm tra trực tiếp của Ban Tổ chức (BTC) tại [https://it-hackathon-2026.vercel.app/](https://it-hackathon-2026.vercel.app/).
3. Hai bản cài đặt Exact Vector Checker của đội: `checker/exact_checker.py` (Python stdlib) và `build/checker_bin(.exe)` (C++20).

---

## 1. Kiến trúc & Hành vi quan sát được trên Web Checker của BTC

Kết quả kiểm tra trực tiếp trên trang web demo của BTC (`https://it-hackathon-2026.vercel.app/`, thực hiện ngày 19/12/2026):

- **Kiến trúc thực thi:** Chạy 100% phía trình duyệt (client-side React + Web Worker `layoutAnalysis.worker`). Không gọi backend API khi chấm và không cung cấp mã nguồn checker tải về.
- **Chuẩn kiểm tra hình học:** Dùng tọa độ vector thực `double`, gốc $(0, 0)$ ở góc dưới-trái, $x$ sang phải ($L$), $y$ hướng lên ($W$), xoay ngược chiều kim đồng hồ, cấm lật gương, khe dao cắt $g = 1.0\text{ mm}$, sai số dung sai $\varepsilon \approx 10^{-6}\text{ mm}$.
- **Hành vi UI đáng lưu ý khi thao tác với công cụ demo web của BTC (`https://it-hackathon-2026.vercel.app/`):**
  - Khi bấm `Import layout`, checker kiểm tra cấu trúc và tính hợp lệ hình học cơ bản (số đỉnh, chống lật gương, sai số khớp $\le 10^{-6}\text{ mm}$) ngay tại bước nhập file; nếu sai sẽ từ chối toàn bộ file với thông báo `Invalid layout file.`.
  - **Giới hạn 400 mảnh trên canvas web demo:** Giao diện React chặn nhập quá 400 mảnh đặt (`The 400-piece limit has been reached to keep the app responsive.`).
  - **Nút `Open JSON file` tự đổi tên `pieces[i].id` sang `"A"`, `"B"`, `"C"`...:** Để giữ nguyên `piece_id` gốc của file JSON khi demo trên web BTC, cần dán trực tiếp nội dung JSON đầu vào vào ô `JSON input` bên trái trước khi bấm `Import layout`.
  - **Giới hạn góc xoay `{0°, 90°, 180°, 270°}` của trình `Import layout` trên bản web demo:** Dù đề thi chính thức và slide Luật 4/7 trên chính web ghi rõ góc xoay liên tục $[0^\circ, 360^\circ)$, kiểm tra mã nguồn frontend công khai (`rs()` trong `index.js`) xác nhận trình `Import layout` phía web demo chỉ khớp đúng 4 góc `[0, 90, 180, 270]`. Đội đã tích hợp **Chế độ Xoay Kép (`--rotation-mode free|ortho90`)** trên cả C++20 Core, Exact Checker và MarkerFlow Studio để chuyển 1-click giữa `360° Liên tục` (tối đa mật độ theo đề) và `90° Trực giao` (giữ canh vải & tương thích web demo BTC).
  - **Phát hiện lỗ hổng collinearity trong Web Worker bản demo (`layoutAnalysis.worker`):** Khi kiểm chứng các sơ đồ `ortho90` có cạnh chéo song song cách nhau $\ge 1\text{ mm}$ (`set_000918`, `syn_03`, `syn_10`), hàm giao đoạn thẳng số thực `ft()` trong bản demo web bỏ sót bước kiểm tra đồng phẳng (`cross((e-t), (n-t)) == 0`) khi 2 cạnh song song (`|m| <= 1e-12`), dẫn tới báo giao giả ngay cả khi hai cạnh song song cách nhau tới **35.36 mm**! Khi bổ sung đúng 1 dòng kiểm tra đồng phẳng vào bản copy kiểm chứng cục bộ, cả 3 sơ đồ trên đều đạt **`VALID, 0 lỗi`** khớp chính xác `n = 13 (79.42%)`, `n = 18 (85.17%)`, `n = 16 (80.50%)`. Trên các sơ đồ đa giác lõm vuông góc + hình tròn (`syn_05_concave_L_interlock` 16 bộ / 83.63%, `syn_06_concave_U_pocket` 23 bộ / 79.69%, `syn_01_circles` 26 bộ / 78.41%), đầu ra `ortho90` của đội đạt **`Status: VALID, Violations: 0`** trực tiếp trên bản web demo BTC nguyên bản!
  - Ô `JSON output` trên web tự đổi tên nhãn mảnh hiển thị theo vị trí (`A1`, `A2`, `B1`) và làm tròn số rất sát số nguyên (ví dụ `60.9999995` hiển thị thành `61`) khi hiển thị, nhưng bộ chấm nội bộ vẫn chấm bằng tọa độ thực nhập vào.
  - Khi xuất hiện **bất kỳ vi phạm nào** (`Status: INVALID`), bảng `CUTTING SUMMARY` của BTC luôn trả về `Sets: 0`, `Fabric waste ratio: 100.0%`, `Waste area: 9,000,000 mm²`.

---

## 2. Bảng bằng chứng thực nghiệm trên Web Checker BTC (Cases A–H2)

Đầu vào chuẩn sử dụng cho tất cả các ca A–H2 (đúng ví dụ của đề thi):
```json
{
  "L": 6000,
  "W": 1500,
  "pieces": [
    {"id": "R1", "quantity": 2, "vertices": [[0,0],[60,0],[60,80],[0,80]]},
    {"id": "C1", "quantity": 1, "radius": 50}
  ]
}
```
Diện tích chuẩn 1 bộ: $A_{\text{set}} = 2 \times (60 \times 80) + \pi \times 50^2 = 9600 + 7853.98163397\dots = 17{,}453.98163397\text{ mm}^2$.

| Ca test | Mô tả đầu ra nộp lên Web BTC | Kết quả quan sát trên Web BTC | Kết quả Checker của đội (Py & C++20) | Khớp? |
|---|---|---|---|---|
| **Case A** | 2 bộ hợp lệ đầy đủ (đúng ví dụ đề) | `VALID`, `Sets: 2`, `Waste area: 8,965,092.037 mm²`, `Violations: 0` | `valid: true`, `n: 2`, `waste_area: 8965092.036732`, `errors: []` | Khớp 100% |
| **Case B** | Danh sách rỗng `{"placements": []}` | `VALID`, `Sets: 0`, `Waste area: 9,000,000 mm²`, `Violations: 0` | `valid: true`, `n: 0`, `waste_area: 9000000.0`, `errors: []` | Khớp 100% |
| **Case C** | Bộ 1 hợp lệ; Bộ 2 có 2 mảnh `R1` chồng lấn nội bộ | `INVALID`, **`Sets: 0`**, `Waste area: 9,000,000 mm²`, `Kerf Gap Violation (< 1 mm)` | `valid: false`, `n: 0`, `raw_set_count: 2`, `invalid_set_ids: [2]`, `CLEARANCE_VIOLATION` | Khớp 100% |
| **Case D** | Bộ 1 và Bộ 2 hợp lệ riêng lẻ, nhưng `C1` (bộ 1) cách `R1` (bộ 2) đúng `0.5 mm` | `INVALID`, **`Sets: 0`**, `Waste area: 9,000,000 mm²`, `Kerf Gap Violation (< 1 mm)` | `valid: false`, `n: 0`, `raw_set_count: 2`, `invalid_set_ids: [1, 2]`, `min_clearance_mm: 0.5` | Khớp 100% |
| **Case E** | Bộ 1 hợp lệ; Bộ 2 thiếu 1 mảnh `R1` | `INVALID`, **`Sets: 0`**, `Waste area: 9,000,000 mm²`, `Incomplete Set` | `valid: false`, `n: 0`, `raw_set_count: 2`, `invalid_set_ids: [2]`, `INCOMPLETE_SET` | Khớp 100% |
| **Case F** | Bộ 1 hợp lệ; Bộ 2 có 1 mảnh `R1` bị lật gương | Bị từ chối ngay khi import: `Invalid layout file.` | `valid: false`, `n: 0`, `invalid_set_ids: [2]`, `RIGID_TRANSFORM_VIOLATION` | Khớp (chặn lỗi) |
| **Case G** | Bộ 1 hợp lệ; Bộ 2 có 1 mảnh `R1` thiếu 1 đỉnh (chỉ còn 3 đỉnh) | Bị từ chối ngay khi import: `Invalid layout file.` | `valid: false`, `n: 0`, `invalid_set_ids: [2]`, `VERTEX_COUNT_MISMATCH` | Khớp (chặn lỗi) |
| **Case H1** | 1 bộ, khoảng cách 2 mảnh `R1` bằng `0.9999995 mm` ($1 - 5 \times 10^{-7}$) | `VALID`, `Sets: 1`, `Waste area: 8,982,546.018 mm²`, `Violations: 0` | `valid: true`, `n: 1`, `min_clearance_mm: 0.9999995` | Khớp 100% |
| **Case H2** | 1 bộ, khoảng cách 2 mảnh `R1` bằng `0.999998 mm` ($1 - 2 \times 10^{-6}$) | `INVALID`, **`Sets: 0`**, `Waste area: 9,000,000 mm²`, `Kerf Gap Violation (< 1 mm)` | `valid: false`, `n: 0`, `min_clearance_mm: 0.999998`, `CLEARANCE_VIOLATION` | Khớp 100% |

---

## 3. Làm rõ mâu thuẫn câu chữ trong đề thi & Quyết định chuẩn chấm của đội

Trong `02 - Đề thi IT Hackathon 2026.docx` tồn tại hai cách diễn đạt khác nhau về trường hợp có bộ vi phạm:
- Đoạn mô tả checker (trang 1): *"Số bộ cuối cùng được ghi nhận là số bộ sau khi đã trừ các bộ bị vi phạm."*
- Đoạn lưu ý dữ liệu (trang 3) & mục Chấm điểm (trang 4): *"chỉ một vi phạm khe là lời giải bị tính $n = 0$"* và *"Bộ test không hợp lệ hoặc vượt quá 2 phút có $WA = L \times W$ và vẫn cộng vào tổng."*

**Quyết định kỹ thuật (đã đối chiếu thực tế):**
Bằng chứng từ Cases C, D, E, H2 trên web checker của BTC xác nhận rõ hệ thống chấm hoạt động theo nguyên tắc **all-or-nothing** (`valid = false` $\implies$ `n = 0`, `waste_area = fabric_area`, `utilization = 0.0`).
Do đó, cả `checker/exact_checker.py` lẫn `build/checker_bin(.exe)` đều khóa chặt chuẩn **all-or-nothing** cho các trường `n`, `waste_area`, `utilization`, đồng thời vẫn trả đầy đủ `raw_set_count`, `invalid_set_ids[]` và `errors[]` (kèm tọa độ `location`) để Solver tự sửa lỗi và Web UI tô đỏ đúng điểm vi phạm.

---

## 4. Xác minh thuật toán hình học & Đối chiếu Python vs C++20

### 4.1 Các hạt nhân toán học được cài đặt đồng nhất (IEEE-754 `double`)
1. **Khớp bản sao cứng (Rigid Fit không lật, không co giãn):**
   Với các đỉnh đầu vào $P_1,\dots,P_m$ và đỉnh nộp $Q_1,\dots,Q_m$, tính trung bình $\bar{P}, \bar{Q}$, vectơ quy tâm $p_i = P_i - \bar{P}$, $q_i = Q_i - \bar{Q}$ và tích quay số phức:
   $$\text{Re}(z) = \sum_{i=1}^m (p_{ix} q_{ix} + p_{iy} q_{iy}), \qquad \text{Im}(z) = \sum_{i=1}^m (p_{ix} q_{iy} - p_{iy} q_{ix}), \qquad \theta = \operatorname{atan2}(\text{Im}(z), \text{Re}(z))$$
   Bản khớp chính xác $Q_{\text{fit},i} = \bar{Q} + \operatorname{Rot}(\theta) p_i$. Mọi kiểm tra nằm trong vải và khe $1\text{ mm}$ đều chạy trên $Q_{\text{fit}}$. Không loại bỏ đỉnh thẳng hàng trước khi khớp.
2. **Khoảng cách chính xác cho cả 3 cặp hình học:**
   - *Đa giác – Đa giác:* Kiểm tra cắt cạnh (kèm cắt tỉa AABB từng cạnh), khoảng cách tối thiểu 4 cặp đỉnh–đoạn (bắt trọn cả chạm đỉnh và trùng cạnh thẳng hàng), và kiểm tra bao hàm hoàn toàn (Jordan Curve Theorem qua ray-casting nửa mở $(y_1 > p_y) \neq (y_2 > p_y)$ cho cả $A_0 \in B$ và $B_0 \in A$). Mảnh nhỏ nằm gọn trong hõm đa giác lõm có biên rời nhau và cả hai kiểm tra ray-casting đều trả `false` nên cho ra đúng khoảng cách biên thực tế.
   - *Đa giác – Hình tròn:* Kiểm tra tâm hình tròn nằm trong đa giác (`dist = 0`), ngược lại `dist = max(0, min_dist(center, edges) - r)` (tự động bắt đúng cả trường hợp đa giác siêu nhỏ nằm gọn trong hình tròn lớn mà không chứa tâm).
   - *Hình tròn – Hình tròn:* `dist = max(0, ||C_1 - C_2|| - (r_1 + r_2))`.
3. **Broad-phase tránh $O(N^2)$:** X-sorted AABB Sweep-and-Prune kèm khởi tạo cận trên từ cặp kề gần nhất theo trục X và ngưỡng cắt động $\text{limit} = \max(1.0, d_{\min})$. Đảm bảo tìm đủ **100%** cặp vi phạm ($< 1.0 - \varepsilon$) đồng thời tính chính xác `min_clearance_mm` toàn cục.

### 4.2 Kết quả kiểm thử đối chiếu Python vs C++20 & Đo tốc độ thực tế
- **Unit & Edge-Case Suite (`pytest tests/ -v`):** **27/27 tests PASS** (chạy so khớp song song Python vs `build/checker_bin.exe` trên từng ca test, bao gồm toàn bộ Cases A–H2, lật gương, co giãn $1.0001\times$, đảo thứ tự đỉnh, thiếu đỉnh, lồng trong hõm chữ L/C, lọt trong ruột đa giác, đa giác nhỏ trong hình tròn lớn, chạm mép vải, đỉnh thẳng hàng, SVG axis-flip, và toàn bộ 25 test tổng hợp `tests/synthetic/`).
- **Benchmark Cross-Check (`--checker-mode both`):** Đã kiểm tra đối chiếu **0 sai lệch** (`checker_parity_mismatches = 0`) trên cả 3 tập chạy thử với `tests/mock_solver.py` (`representative_50`, `hard_15`, `synthetic_25`, tổng cộng 90 bài toán).

Bảng đo tốc độ thực tế giữa Python API (`checker/exact_checker.py`) và C++20 CLI (`build/checker_bin.exe`, đã bao gồm thời gian khởi tạo tiến trình Windows + đọc/parse JSON từ đĩa):

| Bộ test căng tải | Số mảnh đặt | Số bộ $n$ | Python API (ms) | C++20 CLI (ms) | Tốc độ nhanh hơn | Khớp 100% |
|---|---:|---:|---:|---:|---:|---|
| `syn_16_micro_pieces_high_n` (mật độ cao) | 1,533 | 219 | 19.41 | 19.42 | 1.0x (chặn bởi I/O tiến trình) | Có |
| `syn_11_256v_concave` (đa giác lõm 256 đỉnh) | 12 | 3 | 63.19 | 15.78 | **4.0x** | Có |
| `syn_25_kitchen_sink` (hỗn hợp 40 mảnh/bộ) | 120 | 3 | 37.19 | 16.25 | **2.3x** | Có |
| `set_000926` (`hard_15`, rập quần thật) | 510 | 15 | 104.62 | 30.15 | **3.5x** | Có |

---

## 5. Khuyến nghị biên an toàn bắt buộc cho Core Solver (`core/`)

Để tuyệt đối không bị phạt `n = 0` oan trên máy chấm BTC:
1. **Khe cắt nội bộ của Solver:** Dùng $g_{\text{eff}} \ge 1.001\text{ mm}$ (dư tối thiểu $10^{-3}\text{ mm}$, gấp $1000\times$ ngưỡng $\varepsilon = 10^{-6}\text{ mm}$).
2. **Biên tấm vải:** Giữ sai số mép vải an toàn trong $[10^{-4}, L - 10^{-4}] \times [10^{-4}, W - 10^{-4}]$ (hoặc clamp chính xác vào $[0, L] \times [0, W]$ sau khi tính xoay).
3. **Tính tọa độ đỉnh xuất JSON:** Luôn tính trực tiếp từ đa giác gốc $P_i$ và $(\theta, T)$ cuối cùng bằng `double` và in ít nhất **9 chữ số thập phân** (`%.9f`), tránh tích lũy nhiều phép xoay nối tiếp làm trôi `max_rigid_error_mm`.
4. **Cổng xác minh cuối (Self-Check Gate):** Trước khi ghi file kết quả cuối cùng (khi sắp chạm 2 phút), luôn chạy kiểm chứng bằng `checker_bin` (hoặc hàm kiểm tra tương đương trong `core/`); nếu phát hiện bất kỳ bộ lỗi nào, trả về bố cục hợp lệ tốt nhất trước đó thay vì nộp lời giải lỗi để bị tính `n = 0`.
