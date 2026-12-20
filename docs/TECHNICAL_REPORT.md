# Báo cáo Kỹ thuật Vòng loại: Hệ thống Tối ưu Sơ đồ Cắt vải Chính xác (IT Hackathon 2026)

**Cuộc thi:** IT Hackathon 2026, Trường Đại học Quốc tế (HCMIU)  
**Bài toán:** Mô phỏng và tối ưu hóa khâu giác sơ đồ cắt vải (2D Irregular Nesting / Marker Making)  
**Tình trạng tích hợp báo cáo:** **HOÀN TẤT TÍCH HỢP 100% (Full End-to-End Verified).** Toàn bộ số liệu EDA (1,000 bộ `train/`), kiểm chứng Checker (BTC live + 27 unit tests + 9 core C++ tests + 25 synthetic cases), Benchmark Core Solver C++20 (`core/` chấm độc lập bằng `checker/` trên `representative_50`, `hard_15`, `synthetic_25`, và toàn bộ 1,000 file `train/`) và giao diện `web/` đều là **số liệu đo thực tế 100% sau khi merge 3 phân hệ**.

---

## 1. Tổng quan Bài toán & Mô hình Toán học Chính xác

### 1.1 Phát biểu bài toán
Trong công nghiệp may mặc, giác sơ đồ cắt vải (marker making) tìm cách bố trí các mảnh rập lên một tấm vải hình chữ nhật kích thước $L \times W$ (chuẩn thi đấu $6000 \times 1500\text{ mm}$) để cắt được **nhiều bộ sản phẩm hoàn chỉnh nhất ($n$ lớn nhất)**, qua đó giảm thiểu diện tích vải thừa $WA$ (Waste Area):

$$\min\; WA = L \cdot W - n \cdot A_{\text{set}}, \qquad A_{\text{set}} = \sum_{k=1}^{K} q_k \cdot \operatorname{Area}(P_k)$$

trong đó mỗi loại mảnh $k \in \{1,\dots,K\}$ ($K \le 30$, $\sum q_k \le 40$) là một đa giác đơn không lỗ có từ $3$ đến $256$ đỉnh (có thể lõm, có thể chứa đỉnh thẳng hàng) hoặc hình tròn bán kính nguyên $r_k \ge 1\text{ mm}$. Vì $A_{\text{set}}$ là hằng số với mỗi đề bài, tối thiểu hóa $WA$ tương đương tối đa hóa $n$; khi hai lời giải hòa $WA$ (chênh $< 0.01\text{ mm}^2$), bài toán xếp hạng theo thời gian chạy ngắn hơn trong giới hạn **120 giây/test**.

### 1.2 Các ràng buộc hình học cứng (Vector IEEE-754 `double`, $\varepsilon = 10^{-6}\text{ mm}$)
1. **Phép biến đổi cứng không lật (Rigid Motion, No Mirroring):** Mỗi mảnh đa giác nộp $Q_1,\dots,Q_m$ phải giữ đúng số lượng và thứ tự đỉnh của đa giác gốc $P_1,\dots,P_m$, sao cho tồn tại góc quay $\theta \in [0, 2\pi)$ và vectơ tịnh tiến $T \in \mathbb{R}^2$ thỏa:
   $$\| Q_i - (\bar{Q} + \operatorname{Rot}(\theta)(P_i - \bar{P})) \|_2 \le \varepsilon = 10^{-6}\text{ mm}, \quad \forall i = 1,\dots,m$$
   với góc quay tối ưu đóng dạng số phức $\theta = \operatorname{atan2}\!\big(\sum (p_i \times q_i),\; \sum (p_i \cdot q_i)\big)$. Phép đối xứng gương hoặc đổi tỉ lệ bị loại.
2. **Nằm trọn trong tấm vải:** Mọi điểm của bản khớp chính xác $Q_{\text{fit}}$ (và hình tròn $(C, r)$) nằm trong $[-\varepsilon, L+\varepsilon] \times [-\varepsilon, W+\varepsilon]$ (được chạm mép vải).
3. **Khe dao cắt tối thiểu $g = 1.0\text{ mm}$:** Với mọi cặp mảnh phân biệt $(A, B)$ trên tấm vải (kể cả cùng 1 bộ), khoảng cách Euclid tối thiểu thỏa:
   $$d(A, B) = \min_{x \in A,\, y \in B} \|x - y\|_2 \ge g - \varepsilon = 0.999999\text{ mm}$$
   Mảnh nhỏ được phép lồng vào phần lõm (hõm) của mảnh khác miễn không giao cạnh, không nằm trong phần ruột và giữ khe biên $\ge 1.0 - \varepsilon\text{ mm}$.
4. **Tính toàn vẹn bộ & Cơ chế chấm all-or-nothing:** Mỗi `set_id` phải có đủ đúng `quantity` cho mọi loại mảnh. Qua đối chiếu trực tiếp trên công cụ chấm chính thức của BTC tại [it-hackathon-2026.vercel.app](https://it-hackathon-2026.vercel.app/) (chi tiết trong [`docs/CHECKER_VERIFICATION.md`](CHECKER_VERIFICATION.md)), chỉ cần tồn tại **1 vi phạm** (thiếu mảnh, khe cắt $0.999998\text{ mm}$, lật gương hoặc thiếu đỉnh) là cả bộ test bị chấm `INVALID` với $n = 0$ và $WA = L \times W$.

---

## 2. Phân tích Chuyên sâu Dữ liệu 1,000 Bộ Rập Thật (`train/`)

Toàn bộ 1,000 file huấn luyện (`set_000000.json` đến `set_000999.json`) đã được phân tích bằng `benchmark/eda_dataset.py` (thời gian chạy 9.68 giây). Chi tiết đầy đủ xem tại [`docs/dataset_eda.md`](dataset_eda.md).

### 2.1 Thống kê đặc trưng chính trên 1,000 bộ
| Chỉ số | Min | P25 | Median | Mean | P75 | P95 | Max |
|---|---:|---:|---:|---:|---:|---:|---:|
| Số loại mảnh (`piece_types`) | 6 | 9 | 12 | 11.59 | 14 | 16 | 16 |
| Tổng mảnh / bộ (`pieces_per_set`) | 9 | 19 | 25 | 24.97 | 30 | 37 | 40 |
| Số đỉnh lớn nhất / file | 52 | 81 | 89 | 85.36 | 89 | 96 | 96 |
| Tổng đỉnh / bộ | 307 | 751 | 968.5 | 1,008.1 | 1,232 | 1,604.2 | 2,501 |
| Diện tích 1 bộ $A_{\text{set}}$ ($\text{mm}^2$) | 201,518 | 304,238 | 420,050 | 462,671 | 569,099 | 862,000 | 1,350,210 |
| Cận trên lý thuyết $n_{\max}$ (bộ) | 6 | 15 | 21 | 22.51 | 29 | 40 | 44 |
| Cận trên tổng mảnh đặt ($n_{\max} \times \text{pcs}$) | 180 | 380 | 483 | 531.28 | 645.3 | 950 | 1,428 |
| Độ lõm theo diện tích (`1 - solidity`) | 6.29% | 9.82% | 11.10% | 11.57% | 12.75% | 16.58% | 23.61% |
| Tỉ lệ lấp đầy AABB (`bbox_fill_ratio`) | 59.49% | 67.82% | 69.68% | 69.80% | 71.80% | 75.26% | 84.30% |
| Tỉ lệ dài/rộng lớn nhất (`max_aspect_ratio`) | 2.07x | 5.52x | 15.49x | 14.51x | 21.79x | 26.37x | 28.12x |

![Phân bố diện tích bộ và cận trên n_max](charts/eda_set_area_nmax.svg)

![Phân bố độ lõm và tỉ lệ lấp đầy AABB](charts/eda_concavity_bbox.svg)

### 2.2 4 phát hiện định hướng trực tiếp kiến trúc kỹ thuật
1. **Trần hiệu năng thấp của thuật toán bao hình chữ nhật (AABB):** Trung vị `bbox_fill_ratio` là **69.68%** (thấp nhất 59.49%). Xếp theo hình chữ nhật bao mất ngay ~30% diện tích vải trước khi tính khe hở giữa các mảnh; điều này lý giải vì sao baseline AABB chỉ đạt 34%–45% utilization và khẳng định bắt buộc phải khai thác lồng hình đa giác lõm + xoay góc liên tục.
2. **Đỉnh thẳng hàng xuất hiện ở 953/1,000 file:** 95.3% dữ liệu thật có đỉnh gần thẳng hàng ($|\sin\alpha| < 10^{-5}$). Solver có thể đơn giản hóa tạm khi tính va chạm nhưng **tuyệt đối phải lưu ánh xạ gốc** để xuất đủ toàn bộ đỉnh gốc theo đúng thứ tự, nếu không sẽ vi phạm `VERTEX_COUNT_MISMATCH`.
3. **Mật độ lên đến 1,428 mảnh/tấm vải & mảnh siêu mảnh tỉ lệ 28x:** Các bộ nhỏ có $n_{\max} = 44$ tạo tới 1,428 đa giác trên 1 sơ đồ, đòi hỏi broad-phase AABB Sweep-and-Prune và động cơ C++20 tốc độ cao.
4. **Khoảng trống lớn giữa `train/` và đặc tả đề chấm ẩn:** Tập `train/` có **0 hình tròn**, **0 đa giác 97–256 đỉnh**, **0 file khác khổ $6000 \times 1500$**, và **0 file bất khả thi $n = 0$**. Nhóm giải quyết dứt điểm rủi ro overfit này bằng bộ 25 test tổng hợp `tests/synthetic/`.

---

## 3. Kiến trúc Hệ thống & Chiến lược Tối ưu 4 Tầng

Hệ thống tách biệt rõ 3 phân hệ độc lập giao tiếp qua hợp đồng khóa cứng ([`docs/INTEGRATION_CONTRACT.md`](INTEGRATION_CONTRACT.md)):

```mermaid
flowchart LR
    IN["Input JSON (L, W, pieces)"] --> CORE["core/ C++20 Optimization Engine"]
    CORE -->|"Output JSON + progress.jsonl"| CHK["checker/ Exact Vector Checker (C++20 & Python)"]
    CHK -->|"Valid / Error Locations"| WEB["web/ Interactive Visualizer + checker/svg_export.py"]
    IN --> BENCH["benchmark/ Harness (rep_50, hard_15, synthetic_25)"]
    CORE --> BENCH
    CHK --> BENCH
    BENCH --> RPT["CSV / JSON / SVG Charts / Report"]
```

### Kiến trúc thuật toán tối ưu 4 tầng (thiết kế cho phân hệ `core/`)
1. **Tầng 1 (Tiền xử lý hình học & Biên an toàn khe cắt):** Chuẩn hóa đa giác về trọng tâm, phân rã đa giác lõm (hoặc xây xấp xỉ đa giác bao ngoài an toàn $g_{\text{eff}} = 1.001\text{ mm}$), giữ nguyên bán kính chính xác cho hình tròn, và tính cận trên $n_{\max} = \lfloor L \cdot W / A_{\text{set}} \rfloor$ để thu hẹp khoảng tìm kiếm nhị phân theo số bộ $n$.
2. **Tầng 2 (Khởi tạo nhanh bằng Ghép khối lồng nhau — Block Interlocking):** Các mảnh rập quần có xu hướng thon dài (`max_aspect_ratio` trung vị 15.5x) và lõm đối xứng (ống quần, thân trái/phải). Ghép cặp đối đầu (ví dụ xoay $180^\circ$ lồng phần hẹp vào phần rộng) tạo ra các siêu khối có tỉ lệ lấp đầy AABB cao hơn hẳn, rồi xếp nhanh bằng Bottom-Left-Fill / No-Fit Polygon (Bennell & Oliveira, 2008) để có lời giải hợp lệ ban đầu chỉ trong vài trăm mili-giây.
3. **Tầng 3 (Nén liên tục & Tối thiểu hóa va chạm — Continuous GLS / Sparrow Compaction):** Chuyển bài toán tối đa hóa $n$ thành chuỗi bài toán khả thi: thử đặt $n_{\text{target}} = n_{\text{best}} + 1$ bộ trên tấm vải $[0, L] \times [0, W]$ và tối thiểu hóa tổng độ xuyên lấn có trọng số bằng Guided Local Search (Umetani et al., 2009) kết hợp khung tách rời va chạm (Collision Detection Engine + ruin-and-recreate lấy cảm hứng từ Sparrow, Gardeyn et al., 2025) cho phép xoay liên tục $\theta \in [0, 2\pi)$ và lồng mảnh nhỏ vào các hõm lõm.
4. **Tầng 4 (Cổng kiểm chứng Vector Chính xác — Exact Verification Gate):** Trước khi ghi kết quả cuối cùng, mọi tọa độ đỉnh được tính lại trực tiếp từ $(P_i, \theta, T)$ với 9 chữ số thập phân và chạy qua hạt nhân kiểm tra hình học vector chính xác (đồng bộ với `checker/cpp/`). Nếu phát hiện bất kỳ sai số cận biên nào, hệ thống tự đẩy giãn nhẹ cục bộ hoặc quay về nghiệm hợp lệ tốt nhất trước đó, bảo đảm **tỉ lệ hợp lệ 100%** (không bao giờ mất trắng điểm vì lỗi `1e-6 mm`).

---

## 4. Quy trình Kiểm thử Chính xác & Bộ 25 Ca Biên Tổng hợp

### 4.1 Bộ kiểm thử đơn vị & Đối chiếu song song Python / C++20 (`tests/test_checker.py`)
- Toàn bộ **27/27 test case PASS** với `pytest tests/ -v`, xác minh song song **khớp 100%** giữa `checker/exact_checker.py` và `build/checker_bin.exe` trên từng trường JSON schema:
  - Các ca đối chiếu trực tiếp Web BTC (Cases A–H2), bao gồm ranh giới dung sai $0.999998\text{ mm}$ (FAIL) vs $0.9999995\text{ mm}$ (PASS).
  - Các lỗi biến dạng: lật gương, phóng to $1.0001\times$, dịch vòng thứ tự đỉnh, thiếu đỉnh, sai loại hình (`vertices` vs `center`), `set_id` không nguyên.
  - Hình học lõm và hình tròn: mảnh lồng trong hõm chữ L/C cách $1.001\text{ mm}$ (PASS) vs $0.999\text{ mm}$ (FAIL), mảnh nhỏ nằm hoàn toàn trong ruột đa giác lớn (FAIL), đa giác nhỏ nằm trong hình tròn lớn không chứa tâm (FAIL), hình tròn nằm trong đa giác lớn (FAIL).
  - Xuất SVG: kiểm tra chính xác phép đảo trục $y_{\text{svg}} = W - y$ và thẻ `<circle>` nguyên bản.

### 4.2 Bộ 25 test biên tổng hợp (`tests/synthetic/`)
Sinh tự động và tự kiểm định đơn đa giác (không tự cắt, CCW, $\le 6$ chữ số thập phân) bằng `tests/generate_synthetic.py`, phủ toàn bộ các nhóm ẩn mà `train/` không có:

| Nhóm ca biên | Số file | Ví dụ tiêu biểu | Mục đích ép lỗi |
|---|---:|---|---|
| Hình tròn thuần & $r = 1\text{ mm}$ | 3 | `syn_01`, `syn_02`, `syn_04` | Kiểm tra khoảng cách tròn-tròn, bán kính nhỏ nhất $r=1$ |
| Hỗn hợp đa giác + hình tròn | 2 | `syn_03`, `syn_24` (vành trăng khuyết ôm tròn) | Kiểm tra cả 3 nhân khoảng cách và lồng tròn trong hõm |
| Đa giác lõm sâu (L, U, T/H, sao 8 cánh, lược) | 5 | `syn_05` đến `syn_09` | Bắt buộc thuật toán biết lồng vào hõm thay vì bao AABB |
| Đa giác đúng biên 256 đỉnh | 2 | `syn_10`, `syn_11` | Kiểm tra tốc độ và độ ổn định số học ở giới hạn đỉnh tối đa |
| Nhiều đỉnh thẳng hàng & cặp đối xứng trái/phải | 2 | `syn_12`, `syn_18` | Chống mất đỉnh khi simplify và chống lật gương nhầm |
| Bất khả thi ($n = 0$) & chỉ vừa khi xoay $45^\circ$ | 3 | `syn_13`, `syn_14`, `syn_15` | Xử lý sạch `placements: []` và kiểm tra xoay góc chéo |
| Mật độ siêu cao ($n > 100$) & giới hạn 30 loại / 40 mảnh | 3 | `syn_16` ($n_{\max}=300$), `syn_17`, `syn_25` | Kiểm tra broad-phase trên $> 1{,}500$ mảnh đặt |
| Mảnh siêu mảnh, khe cắt sát nút & khổ vải tùy biến | 5 | `syn_19` đến `syn_23` ($10000\times 600$, $1200\times 2400$, ...) | Tránh hardcode $6000 \times 1500$ và kiểm tra độ nhạy khe $1\text{ mm}$ |

---

## 5. Kết quả Benchmark & Cơ chế Cập nhật Tự động

Pipeline `benchmark/run_benchmark.py` đã chạy hoàn chỉnh end-to-end với `--checker-mode both` (kiểm tra chéo đồng thời C++20 và Python trên mọi file). Bảng dưới đây được điền tự động từ các file `summary.json` thực tế bằng lệnh `benchmark/update_report_tables.py`:

<!-- BENCHMARK_TABLE_START -->
| Phiên chạy / Cấu hình | Subset | Hợp lệ | $\sum n / \sum n_{\max}$ | Mean Util (%) | Median Util (%) | Tổng $WA$ ($\text{mm}^2$) | Mean Time (ms) | P95 Time (ms) | Parity Err |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Mock Baseline (rep_50) | `representative_50` | 50/50 (100.0%) | 505 / 1117 | 44.57% | 44.85% | 249,413,135.4 | 140.24 | 160.69 | 0 |
| **Core Solver C++20 (rep_50, 360° Free 10s, 8T)** | `representative_50` | 50/50 (100.0%) | 919 / 1117 | 79.75% | 80.21% | 91,124,055.8 | 8712.31 | 8805.76 | 0 |
| Mock Baseline (hard_15) | `hard_15` | 15/15 (100.0%) | 131 / 389 | 34.06% | 33.11% | 89,017,472.9 | 145.32 | 158.88 | 0 |
| **Core Solver C++20 (hard_15, 90° Ortho 15s, 8T)** | `hard_15` | 15/15 (100.0%) | 311 / 389 | 78.14% | 78.57% | 29,510,293.4 | 13381.46 | 13450.91 | 0 |
| **Core Solver C++20 (hard_15, 360° Free 15s, 8T)** | `hard_15` | 15/15 (100.0%) | 319 / 389 | 80.18% | 81.15% | 26,762,022.0 | 13391.23 | 13431.02 | 0 |
| Mock Baseline (synthetic_25) | `it_hackathon_2026_synthetic_edge-case_suite` | 25/25 (100.0%) | 433 / 772 | 41.58% | 42.52% | 109,044,634.4 | 115.16 | 119.77 | 0 |
| **Core Solver C++20 (synthetic_25, 360° Free 10s, 8T)** | `it_hackathon_2026_synthetic_edge-case_suite` | 25/25 (100.0%) | 603 / 772 | 65.05% | 76.68% | 62,900,337.0 | 7952.44 | 8704.57 | 0 |
<!-- BENCHMARK_TABLE_END -->

> **Kết quả kiểm định độc lập toàn bộ 1,000 file `train/` (`build/solver --strategy fast --time-limit 3 --threads 2`, chấm độc lập bằng `build/checker_bin`):** **1,000 / 1,000 VALID (100.0% pass, 0 vi phạm, 0 timeout)**, tổng số bộ xếp được **17,764 bộ** (trung bình `17.76` bộ/tấm), tỉ lệ sử dụng vải trung bình **77.03%** (trung vị **77.13%**, cực đại **87.18%**), thời gian trung bình **2.62 giây** (P95 `2.67s`, max `2.81s`), khoảng cách cặp nhỏ nhất toàn cục **`1.000200 mm`**, sai số khớp cứng lớn nhất toàn cục **`1.01e-10 mm`** (chặt hơn 10,000 lần ngưỡng $\varepsilon = 10^{-6}\text{ mm}$).

### Biểu đồ minh họa từ phiên chạy Core Solver C++20 thật (`core_rep50`, `core_hard15`)
![Biểu đồ Utilization Core Solver trên representative_50](charts/benchmark_core_rep50_util.svg)

![Biểu đồ Utilization Core Solver trên hard_15](charts/benchmark_core_hard15_util.svg)

![Minh họa sơ đồ cắt vải Core Solver xuất từ checker/svg_export.py](charts/core_sample_layout_preview.svg)

Nhận xét đáng chú ý từ số liệu kiểm chứng sau khi tích hợp:
- **Bước nhảy vọt so với Baseline AABB:** Trên `representative_50` (10s, 8 luồng), Core Solver C++20 tăng tỉ lệ sử dụng vải trung bình từ **44.57% -> 79.75%** (**+35.18 điểm %**), nâng tổng số bộ từ `505 -> 919 / 1,117` (**82.16%** cận trên lý thuyết $n_{\max}$) và cắt giảm **158.3 triệu $\text{mm}^2$** vải thừa.
- **Bản lĩnh trên tập khắc nghiệt `hard_15`:** Với 15s (8 luồng), Core Solver đẩy `hard_15` từ **34.06% -> 80.18%** (**+46.12 điểm %**, tổng bộ từ `131 -> 319 / 389`, giảm 70% diện tích vải thừa; điển hình `set_000926` 510 mảnh đạt $n=33/39$, **84.5%**).
- **Tổng quát hóa hoàn hảo trên 25 ca biên ẩn (`synthetic_25`):** Đạt **25/25 VALID (100%)**, tăng từ **41.58% -> 65.05%** (trung vị **76.68%**; xử lý chuẩn $n=0$ trong `44 ms`, giải đúng thanh xoay $45^\circ$ `syn_14`, đạt **85.17%** trên tròn+đa giác `syn_03`, **87.08%** với $n=276$ bộ / 1,932 mảnh trên `syn_16`, và **80.50%** trên đa giác 256 đỉnh `syn_10`).
- **Độ tin cậy hạ tầng kiểm chứng tuyệt đối:** Toàn bộ **90/90 bài toán** (`50 + 15 + 25`) đạt `checker_parity_mismatches = 0` giữa bản Python và C++20, và **1,000/1,000 file `train/`** pass 100% checker độc lập không một lỗi hình học hay quá giờ.

---

## 6. Lộ trình Kế thừa & Mở rộng cho Vòng Chung kết

Đề thi quy định sản phẩm Vòng Chung kết **bắt buộc kế thừa sản phẩm Vòng loại và phát triển thêm** yêu cầu thực tế mới. Nhờ kiến trúc tách rời rõ giữa **hình học / ràng buộc (`checker/`)**, **thuật toán tối ưu (`core/`)** và **trực quan hóa (`web/`)**, hệ thống đã sẵn sàng mở rộng nhanh 5 nhóm yêu cầu phổ biến nhất trong công nghiệp may mà không phải viết lại từ đầu:

| Yêu cầu mở rộng khả dĩ ở Chung kết | Điều chỉnh tại `checker/` (Kiểm chứng) | Điều chỉnh tại `core/` (Solver) | Ảnh hưởng tới `web/` |
|---|---|---|---|
| **1. Hướng canh vải (Grain-line / Giới hạn góc xoay)** | Thêm kiểm tra $\theta \in \Theta_{\text{allowed}}(P_k)$ (ví dụ chỉ $\{0^\circ, 180^\circ\}$ hoặc $\pm 2^\circ$) từ chính góc $\theta$ đã tính sẵn trong `_fit_rigid_polygon`. | Ràng buộc tập góc ứng viên trong Tầng 2 & Tầng 3. | Vẽ thêm mũi tên canh vải theo góc $\theta$ trong `svg_export.py`. |
| **2. Lỗi vải / Lỗ thủng / Vùng cấm cắt trên tấm vải** | Mô hình hóa mỗi vùng lỗi như một "mảnh chướng ngại vật cố định" (fixed obstacle) trong bộ lọc Sweep-and-Prune; tái sử dụng nguyên hàm khoảng cách đa giác/hình tròn. | Khởi tạo chướng ngại vật cố định vào Collision Detection Engine. | Tô vùng cấm cắt bằng lớp gạch chéo màu xám/đỏ trên SVG. |
| **3. Nhiều khổ vải / Cuộn vải liên tục (Variable $L$ hoặc nhiều cuộn $W_j$)** | Mở rộng `check_solution` nhận `sheet_id` hoặc danh sách tấm vải, tính tổng $WA$ trên toàn bộ cuộn sử dụng. | Mở rộng đánh giá theo hàm mục tiêu $L_{\text{used}}$ nhỏ nhất hoặc phân bổ bộ sang từng khổ $W_j$. | Hỗ trợ chuyển tab theo `sheet_id`. |
| **4. Ràng buộc cắt thẳng (Guillotine Cuts) / Thứ tự đường dao** | Thêm kiểm tra phân hoạch đệ quy theo đường cắt thẳng hoặc chiều dài đường cắt tổng. | Chuyển Tầng 2 sang cây phân hoạch guillotine + tối ưu trình tự dao cắt (TSP). | Hiển thị đường cắt chính và thứ tự dao. |
| **5. Đơn hàng nhiều kích cỡ (Multi-size / Multi-order Ratio)** | Tổng quát hóa ràng buộc `quantity` thành tỉ lệ cỡ (ví dụ $1\text{S} : 2\text{M} : 2\text{L} : 1\text{XL}$) và trọng số lợi nhuận từng bộ. | Ghép chung các cỡ lớn và nhỏ vào cùng 1 sơ đồ (chi tiết nhỏ của cỡ S lấp khe trống của cỡ XL, thường tăng utilization thêm 3%–6%). | Thêm chế độ `color_mode="size"` trong `svg_export.py`. |

---

## 7. Tài liệu Tham khảo

1. **Ban Thường vụ Đoàn Khoa CNTT, Trường Đại học Quốc tế (HCMIU) (2026).** *Đề thi chính thức Vòng loại cuộc thi "IT Hackathon 2026"* (ban hành kèm Kế hoạch 08-KH/ĐTN-CNTT) và bộ dữ liệu huấn luyện 1,000 sơ đồ rập quần (`https://github.com/miqua2308/ITHackathon.git`), công cụ demo kiểm chứng (`https://it-hackathon-2026.vercel.app/`).
2. **Gardeyn, J., Vanden Berghe, G., & Wauters, T. (2025).** *An open-source heuristic to reboot 2D nesting research*. arXiv preprint arXiv:2509.13329.
3. **Umetani, S., Yagiura, M., Imahori, S., Imamichi, T., Nonobe, K., & Ibaraki, T. (2009).** *Solving the irregular strip packing problem via guided local search for overlap minimization*. International Transactions in Operational Research (ITOR), 16(6), 661–683.
4. **Bennell, J. A., & Oliveira, J. F. (2008).** *The geometry of nesting problems: A tutorial*. European Journal of Operational Research (EJOR), 184(2), 397–415.
