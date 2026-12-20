# Kịch bản Trình bày & Demo Sản phẩm 5 Phút cho Ban Giám khảo (`docs/DEMO_SCRIPT.md`)

**Mục tiêu:** Chứng minh trong đúng 5 phút rằng sản phẩm của đội không chỉ là một bản thử nghiệm chạy được trên vài ví dụ, mà là một **hệ thống kỹ thuật chuẩn xác, đo kiểm được trên 1,000 bộ rập thật, chống sập ở mọi ca biên ẩn và sẵn sàng kế thừa ngay cho Vòng Chung kết**.

**Chuẩn bị trước giờ trình bày (Checklist 60 giây trước khi lên sân khấu):**
- Mở sẵn 3 cửa sổ/tab:
  1. Web UI của đội (`web/`) đã load sẵn 1 bộ khó trong `hard_15` và 1 bộ biên trong `tests/synthetic/` (ví dụ `syn_24_crescent_wrapping_circle.json` hoặc `syn_06_concave_U_pocket.json`).
  2. Tab trình duyệt mở trang chấm chính thức của BTC: `https://it-hackathon-2026.vercel.app/` (để chứng minh live import lời giải của đội đạt `Status: VALID`).
  3. Terminal mở tại thư mục gốc repo với 2 lệnh chạy sẵn trong history: `pytest tests/ -v` và lệnh benchmark nhanh trên `hard_15`.
- Chuẩn bị sẵn 1 file JSON đầu ra hợp lệ của Core Solver trên `set_000000.json` (hoặc 1 ca `hard_15`) để import trực tiếp lên web BTC nếu mạng ổn định; lưu sẵn bản backup SVG phòng trường hợp mất mạng phòng thi.

---

## Dòng thời gian Trình bày Chi tiết (Tổng: 5 phút 00 giây)

### 0:00 – 0:45 | Mở đầu: Chẩn đoán bản chất bài toán bằng dữ liệu thật (45 giây)
- **Thông điệp chính:** Trước khi viết thuật toán, nhóm đã phân tích toàn bộ 1,000 file `train/` và đối chiếu trực tiếp công cụ chấm của BTC.
- **Số liệu neo sự chú ý của BGK (trình chiếu biểu đồ `docs/charts/eda_concavity_bbox.svg`):**
  - Rập quần thật có độ lõm trung vị **11.1%** (tối đa **23.6%**), mảnh dài tỉ lệ lên tới **28:1**, và **trung vị tỉ lệ lấp đầy AABB chỉ 69.7%** (tức dùng bounding box tự mất ~30% diện tích vải ngay lập tức).
  - **953/1,000 file** chứa đỉnh thẳng hàng, và tập `train/` hoàn toàn **không có hình tròn hay đa giác 97–256 đỉnh** trong khi đề chấm ẩn có thể có.
  - Qua kiểm chứng thực tế trên web chấm của BTC, hệ thống chấm theo cơ chế **all-or-nothing**: chỉ cần 1 cặp mảnh cách nhau `0.999998 mm` là toàn bộ bài test rơi về `n = 0`.

### 0:45 – 2:00 | Kiến trúc hệ thống & Thuật toán Tối ưu 4 tầng (1 phút 15 giây)
- **Trình bày sơ đồ 3 phân hệ tách biệt (`core/`, `checker/`, `web/`):**
  - Nhấn mạnh thiết kế theo hợp đồng giao tiếp rõ ràng để dễ kế thừa phát triển thêm ở Chung kết.
- **Giải thích ngắn gọn chiến lược 4 tầng của Solver:**
  1. Tiền xử lý biên an toàn khe cắt ($g_{\text{eff}} \ge 1.001\text{ mm}$, gấp $1000\times$ sai số $\varepsilon = 10^{-6}\text{ mm}$).
  2. Khởi tạo nhanh bằng ghép khối lồng nhau (Block Interlocking) để có nghiệm hợp lệ trong dưới 1 giây.
  3. Tối ưu liên tục xoay tự do + tối thiểu hóa va chạm (Continuous GLS/Sparrow Compaction) tận dụng hõm đa giác lõm để tăng dần số bộ $n$.
  4. Cổng xác minh vector chính xác (Exact Verification Gate) chặn 100% rủi ro nộp bài lỗi.

### 2:00 – 3:30 | Demo Trực tiếp (1 phút 30 giây) — Điểm nhấn ăn điểm cao nhất
- **Bước Demo 1 (40s — Chạy Solver & Trực quan hóa trên Web UI):**
  - Chọn 1 bài khó từ `hard_15` trên giao diện Web UI, bấm chạy Solver và cho BGK thấy đồ thị hội tụ `progress.jsonl` tăng số bộ $n$ theo thời gian thực.
  - Bật chế độ `color_mode="set"` và `show_clearance=True` trên SVG để chứng minh các mảnh rập lõm lồng khít nhau nhưng vẫn giữ khe dao cắt $\ge 1\text{ mm}$ (và hình tròn vẽ bằng `<circle>` chuẩn, trục $y$ hướng lên chính xác).
- **Bước Demo 2 (25s — Kiểm chứng chéo trực tiếp trên Web BTC):**
  - Tải JSON đầu ra từ hệ thống của đội và bấm `Import layout` trực tiếp vào [it-hackathon-2026.vercel.app](https://it-hackathon-2026.vercel.app/) $\rightarrow$ Bấm `Submit layout` hiện `Status: VALID`, số bộ `Sets` và `Waste area` khớp chính xác với Exact Checker của đội.
- **Bước Demo 3 (25s — Chứng minh bộ test biên & tốc độ C++20 Checker):**
  - Chuyển sang Terminal chạy `pytest tests/ -v` (**27/27 pass trong ~1.5 giây**, so khớp 100% Python vs C++20 `checker_bin.exe`), đồng thời chiếu nhanh hình ảnh 1 ca biên từ `tests/synthetic/` (như hình tròn lồng trong hõm trăng khuyết `syn_24` hoặc đa giác lõm 256 đỉnh `syn_11`).

### 3:30 – 4:25 | Kết quả Benchmark định lượng (55 giây)
- **Trình chiếu bảng kết quả trong `docs/TECHNICAL_REPORT.md` và biểu đồ cột Utilization / Runtime:**
  - So sánh trực tiếp **Baseline AABB (`mock_solver`)** (44.6% trên `rep_50`, 34.1% trên `hard_15`) với **Core Solver của đội** sau khi merge: nêu rõ mức cải thiện tỉ lệ sử dụng vải, số bộ $n$ tăng thêm, tổng $WA$ tiết kiệm được và tỉ lệ **100% pass (0 vi phạm, 0 timeout)** trên cả `representative_50`, `hard_15` và `synthetic_25`.
  - Nhấn mạnh tốc độ kiểm chứng C++20: kiểm tra chính xác hơn **1,500 mảnh đặt trong dưới 20 ms**, giúp vòng lặp tự kiểm tra không tốn ngân sách thời gian 2 phút.

### 4:25 – 5:00 | Sẵn sàng kế thừa cho Vòng Chung kết & Kết thúc (35 giây)
- **Trả lời thẳng tiêu chí chọn Top 10 của BTC ("kế thừa Vòng loại để phát triển thêm ở Chung kết"):**
  - Nhờ tách rời hoàn toàn nhân kiểm chứng (`checker/`), động cơ tối ưu (`core/`) và giao diện (`web/`), khi BTC công bố yêu cầu mới trước giờ Chung kết (như **hướng canh vải, vùng lỗi vải, nhiều khổ vải, cắt guillotine, hay ghép nhiều cỡ S/M/L**), nhóm chỉ cần cắm thêm ràng buộc vào đúng lớp tương ứng và kiểm thử lại ngay bằng bộ benchmark có sẵn.
- Cảm ơn BGK và mời đặt câu hỏi.

---

## Bộ 5 Câu hỏi Phản biện Khó thường gặp từ BGK & Cách trả lời gọn

1. **"Làm sao các em chắc chắn thuật toán không bao giờ bị lỗi khe cắt $10^{-6}\text{ mm}$ khi chuyển từ tính toán nội bộ sang file JSON nộp?"**
   - *Trả lời:* Thứ nhất, Solver dùng khe an toàn nội bộ $\ge 1.001\text{ mm}$ (dư gấp $1000\times$ ngưỡng $\varepsilon$). Thứ hai, tọa độ đỉnh cuối cùng được tính trực tiếp từ tọa độ gốc và $(\theta, T)$ bằng `double` với 9 chữ số thập phân (không xoay cộng dồn). Thứ ba, trước khi xuất file, lời giải luôn đi qua Exact Vector Checker C++20 đã đối chiếu khớp 100% với web checker BTC trên biên $0.999998\text{ mm}$ vs $0.9999995\text{ mm}$.

2. **"Tại sao lại xây tới 25 bộ test tổng hợp trong khi BTC đã cho 1,000 file `train/`?"**
   - *Trả lời:* Vì EDA trên toàn bộ 1,000 file `train/` chỉ ra 4 khoảng trống lớn so với đặc tả đề thi: 0 hình tròn, 0 đa giác 97–256 đỉnh, 0 khổ vải khác $6000 \times 1500$, và 0 bài toán bất khả thi $n = 0$. Nếu chỉ test trên `train/`, solver rất dễ sập khi gặp bộ test chấm ẩn. 25 ca trong `tests/synthetic/` khóa chặt toàn bộ các lỗ hổng đó.

3. **"Nếu một bộ test có tới 256 đỉnh và hơn 1,000 mảnh trên tấm vải, thuật toán kiểm tra va chạm $O(N^2)$ có bị quá giờ 2 phút không?"**
   - *Trả lời:* Nhóm không kiểm tra $O(N^2)$ thô. Cả checker Python lẫn C++20 đều dùng X-sorted AABB Sweep-and-Prune kèm cắt tỉa AABB mức cạnh, nên thực đo trên ca căng tải `syn_16` với **1,533 mảnh đặt ($n = 219$ bộ)** chỉ mất **19.4 ms** và trên đa giác lõm 256 đỉnh chỉ mất **15.8 ms** với C++20.

4. **"Nếu Vòng Chung kết thêm yêu cầu tránh lỗ thủng/lỗi trên tấm vải hoặc giới hạn góc xoay canh vải thì mã nguồn hiện tại phải sửa bao nhiêu?"**
   - *Trả lời:* Không phải viết lại kiến trúc. Với lỗi vải, ta đưa vùng lỗi vào danh sách vật cản cố định ngay trong bước Sweep-and-Prune của Checker và Collision Engine của Solver (tái dùng 100% nhân khoảng cách đa giác/hình tròn). Với hướng canh vải, góc xoay $\theta$ đã được tính tường minh ở hàm rigid-fit của Checker nên chỉ cần thêm điều kiện kiểm tra $\theta \in \Theta_{\text{allowed}}$.

5. **"Điểm yếu lớn nhất hiện tại của hệ thống là gì và nhóm sẽ cải thiện gì tiếp?"**
   - *Trả lời thẳng (tránh né sẽ mất điểm với BGK kỹ thuật):* Khó khăn lớn nhất là các bộ có độ lõm cực sâu (>20%) kết hợp tỉ lệ mảnh nhỏ và lớn chênh lệch hàng chục lần trong tập `hard_15`, nơi không gian tìm kiếm xoay liên tục vẫn dễ kẹt ở cực tiểu cục bộ trong giới hạn 2 phút. Hướng cải thiện tiếp theo là mở rộng đa luồng khởi động từ nhiều hạt giống ghép khối (multi-start portfolio) kết hợp thích nghi thời gian chạy theo mật độ bài toán.
