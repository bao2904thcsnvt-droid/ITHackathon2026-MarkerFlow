# Phân tích dữ liệu chuyên sâu (EDA) — 1000 bộ rập huấn luyện (`train/`)

Tài liệu này tổng hợp kết quả phân tích tự động bằng `benchmark/eda_dataset.py` trên toàn bộ **1000 file** trong `data/ITHackathon/train/` (thời gian phân tích: `9.681 s`).

## 1. Tổng quan cấu trúc tập `train/`

- **Kích thước tấm vải quan sát được:** `6000x1500` mm (diện tích `9,000,000 mm²` cho 100% file).
- **Số mảnh hình tròn trong `train/`:** **0** (100% mảnh trong `train/` là đa giác rập quần thật; không có hình tròn và không có đa giác $> 96$ đỉnh).
- **Số file chứa đỉnh gần thẳng hàng ($|\sin\alpha| < 10^{-5}$):** **953 / 1000** file.
- **Hệ quả thiết kế quan trọng:** Tập `train/` KHÔNG phủ hết đặc tả đề thi (thiếu hình tròn, thiếu đa giác 97–256 đỉnh, thiếu khổ vải khác $6000 \times 1500$, thiếu ca bất khả thi $n = 0$). Do đó bộ 25 test biên `tests/synthetic/` là bắt buộc trước khi nộp bài.

## 2. Bảng thống kê phân phối trên 1000 bộ

| Chỉ số | Min | P10 | P25 | Median | Mean | P75 | P90 | P95 | Max |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Số loại mảnh (`piece_types`) | 6 | 7 | 9 | 12 | 11.593 | 14 | 16 | 16 | 16 |
| Tổng mảnh / bộ (`pieces_per_set`) | 9 | 15 | 19 | 25 | 24.974 | 30 | 35 | 37 | 40 |
| Số đỉnh lớn nhất / file (`max_vertices`) | 52 | 75 | 81 | 89 | 85.358 | 89 | 96 | 96 | 96 |
| Tổng đỉnh / bộ (`total_vertices_per_set`) | 307 | 597.9 | 751 | 968.5 | 1008.1 | 1232 | 1475 | 1604.2 | 2501 |
| Diện tích 1 bộ $A_{\text{set}}$ ($\text{mm}^2$) | 201518 | 246242 | 304238 | 420050 | 462671 | 569099 | 745360 | 862000 | 1.35021e+06 |
| Cận trên lý thuyết $n_{\max}$ (bộ) | 6 | 12 | 15 | 21 | 22.508 | 29 | 36 | 40 | 44 |
| Cận trên tổng mảnh đặt ($n_{\max} \times \text{pcs}$) | 180 | 298.8 | 380 | 483 | 531.278 | 645.25 | 832.4 | 950 | 1428 |
| Độ đặc Convex Hull (`solidity`) | 0.7639 | 0.8504 | 0.8725 | 0.889 | 0.8843 | 0.9018 | 0.9113 | 0.9166 | 0.9371 |
| Độ lõm theo diện tích (`concavity = 1 - solidity`) | 0.0629 | 0.0887 | 0.0982 | 0.111 | 0.1157 | 0.1275 | 0.1496 | 0.1658 | 0.2361 |
| Tỉ lệ lấp đầy AABB (`bbox_fill_ratio`) | 0.5949 | 0.6597 | 0.6782 | 0.6968 | 0.698 | 0.718 | 0.7391 | 0.7526 | 0.843 |
| Chiều dài biên lớn nhất (`max_bbox_span_mm`) | 326.3 | 375.19 | 403.467 | 444.365 | 444.195 | 484.39 | 512.64 | 526.924 | 560.91 |
| Tỉ lệ khung mảnh lớn nhất (`max_aspect_ratio`) | 2.068 | 3.7577 | 5.5225 | 15.4865 | 14.5071 | 21.7853 | 23.6102 | 26.3714 | 28.119 |

## 3. Biểu đồ phân bố

### 3.1 Diện tích bộ $A_{\text{set}}$ và Cận trên lý thuyết $n_{\max}$
![Set Area and n_max distribution](charts/eda_set_area_nmax.svg)

### 3.2 Số mảnh mỗi bộ và Độ phức tạp đỉnh đa giác
![Pieces and Vertices distribution](charts/eda_pieces_vertices.svg)

### 3.3 Độ lõm (Concavity) và Tỉ lệ lấp đầy AABB (`bbox_fill_ratio`)
![Concavity vs AABB Fill Ratio](charts/eda_concavity_bbox.svg)

## 4. Hàm ý kỹ thuật cho thuật toán Solver & Checker

1. **Lãng phí cực lớn nếu chỉ dùng AABB:** Trung vị `bbox_fill_ratio` chỉ đạt **69.7%** (và có bộ xuống tới **59.5%**). Nghĩa là một thuật toán chỉ xếp theo hình chữ nhật bao (bounding box) sẽ tự đánh mất ít nhất **30.3%** diện tích vải ngay từ biểu diễn hình học, trước cả khi tính khoảng hở giữa các mảnh.
2. **Quy mô mảnh đặt thực tế trên 1 tấm vải:** Cận trên $n_{\max}$ đạt trung vị **21** bộ và lên tới **44** bộ, tương ứng tối đa **1428** mảnh trên một tấm vải (P95 = **950** mảnh). Điều này chứng minh cả Solver lẫn Checker bắt buộc dùng broad-phase spatial/AABB pruning và nhân C++20 để không bị nghẽn $O(N^2)$.
3. **Độ lõm & Hình dạng rập quần thật:** Độ lõm theo diện tích đạt trung vị **11.10%** và đỉnh tới **23.61%**, kèm tỉ lệ dài/rộng (`max_aspect_ratio`) lên đến **28.1x**. Đây là đặc trưng kinh điển của ống quần, cạp quần và mảnh cong chữ C/J, rất phù hợp với chiến lược **Block Interlocking** (ghép cặp mảnh đối đầu 180° thành siêu khối đặc) kết hợp **Continuous Compaction (GLS/Sparrow)**.

## 5. Danh sách 15 bộ khó nhất (`benchmark/subsets/hard_15.json`)

| Hạng | File | Pcs/Set | Max Verts | $A_{\text{set}}$ ($\text{mm}^2$) | $n_{\max}$ | Concavity | AABB Fill | Difficulty |
|---:|---|---:|---:|---:|---:|---:|---:|---:|
| 1 | `set_000823.json` | 29 | 89 | 221,263.1 | 40 | 23.28% | 60.77% | 0.8066 |
| 2 | `set_000547.json` | 27 | 96 | 261,461.4 | 34 | 23.18% | 64.05% | 0.7746 |
| 3 | `set_000902.json` | 28 | 96 | 472,707.9 | 19 | 22.00% | 59.75% | 0.7715 |
| 4 | `set_000127.json` | 40 | 89 | 436,119.7 | 20 | 16.72% | 62.81% | 0.7519 |
| 5 | `set_000290.json` | 30 | 96 | 400,681.0 | 22 | 21.13% | 61.90% | 0.7493 |
| 6 | `set_000422.json` | 37 | 96 | 562,305.7 | 16 | 18.17% | 63.80% | 0.7486 |
| 7 | `set_000383.json` | 37 | 96 | 1,051,416.2 | 8 | 18.15% | 62.76% | 0.7393 |
| 8 | `set_000579.json` | 28 | 89 | 297,962.0 | 30 | 20.19% | 60.51% | 0.7316 |
| 9 | `set_000147.json` | 30 | 89 | 280,917.8 | 32 | 19.95% | 63.50% | 0.7235 |
| 10 | `set_000134.json` | 29 | 96 | 271,962.0 | 33 | 17.98% | 62.61% | 0.7108 |
| 11 | `set_000268.json` | 26 | 89 | 466,470.9 | 19 | 21.98% | 59.49% | 0.7090 |
| 12 | `set_000768.json` | 26 | 96 | 466,841.2 | 19 | 21.86% | 59.90% | 0.7086 |
| 13 | `set_000375.json` | 30 | 89 | 286,701.6 | 31 | 19.93% | 62.22% | 0.7055 |
| 14 | `set_000214.json` | 36 | 89 | 332,071.1 | 27 | 17.51% | 67.58% | 0.6984 |
| 15 | `set_000926.json` | 34 | 96 | 230,356.3 | 39 | 16.42% | 62.74% | 0.6902 |

## 6. Tập chuẩn đại diện 50 bộ (`benchmark/subsets/representative_50.json`)

Tập `representative_50.json` được lấy mẫu phân tầng (stratified sampling) theo **5 phân vị $n_{\max}$ $\times$ 10 mức điểm độ khó** (tổng 50 file), đảm bảo phản ánh trung thực phân phối cả 1000 bộ trong thời gian benchmark ngắn hơn 20 lần.

- **Phạm vi $n_{\max}$ trong `representative_50`:** 8 đến 42 bộ.
- **Phạm vi `pieces_per_set` trong `representative_50`:** 11 đến 37 mảnh/bộ.
- **Phạm vi `concavity` trong `representative_50`:** 7.09% đến 23.28%.
