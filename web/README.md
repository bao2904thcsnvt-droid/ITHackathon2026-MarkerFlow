# MarkerFlow Studio

**MarkerFlow Studio** là nền tảng Web CAD chạy **offline 100%** cho bài toán lập sơ đồ cắt vải (**Marker Making — IT HACKATHON 2026**): trực quan hóa sơ đồ rập đa giác/hình tròn chính xác theo hệ trục Y-up, chạy solver thời gian thực qua SSE, kiểm định khe dao cắt `>= 1.0 mm` và xuất kết quả JSON/SVG đúng chuẩn BTC.

---

## 1. Chạy nhanh (1 lệnh duy nhất, offline 100%)

### Windows (PowerShell)
```powershell
.\web\start.ps1
```
Hoặc chạy trực tiếp backend (sau khi đã có `web/frontend/dist/`):
```powershell
python web/backend/main.py
```

### Linux / macOS
```bash
chmod +x web/start.sh
./web/start.sh
```

Mở trình duyệt tại: **http://localhost:8000**

> Toàn bộ font (`Inter`, `JetBrains Mono`), icon (`lucide-react`) và bundle UI đã được đóng gói cục bộ trong `web/frontend/dist/` — tắt Wi-Fi hoàn toàn vẫn chạy mượt, không lỗi font/icon.

---

## 2. Build lại Frontend (khi chỉnh sửa UI)

```bash
cd web/frontend
npm install
npm run build
```
Lệnh build kiểm tra chặt TypeScript (`tsc -b`) và xuất bundle tĩnh vào `web/frontend/dist/` để FastAPI phục vụ trực tiếp.

---

## 3. Tích hợp tự động không cần sửa code (Zero-Friction Adapters)

Module `web/backend/adapters.py` tự động phát hiện thành phần thật của các thành viên trong repo:

1. **Solver Adapter (C++20 Native của Quân)**
   - Tự dò theo thứ tự: biến môi trường `SOLVER_BIN` → `build/solver.exe` (Windows) / `build/solver` (Linux/macOS).
   - Gọi đúng chuẩn CLI Contract:
     ```text
     solver --input <in.json> --output <out.json> --time-limit <sec> --threads <N> --seed <S> --strategy <auto|fast|block|gls> --progress-jsonl <progress.jsonl>
     ```
   - Tự động tail `progress.jsonl` và `<out.json>` theo thời gian thực để cập nhật biểu đồ & CAD Viewport mỗi khi tăng số bộ `n`.
   - Khi chưa có binary C++, tự động chuyển sang **Fallback Python Demo Solver** (`Engine: Fallback Demo`) sử dụng cùng giao thức `progress.jsonl`.

2. **Exact Checker & SVG Exporter Adapter (Thiên)**
   - Tự động thử import `checker.exact_checker.check_solution` và `checker.svg_export.export_svg` từ thư mục gốc repo.
   - Khi chưa merge, sử dụng bộ kiểm định hình học chính xác (`fallback_checker.py`) và xuất SVG chuẩn Y-up (`fallback_svg.py`) trả về đúng JSON schema của bài thi.

---

## 4. Các luồng tính năng chính

- **CAD Viewport 2D HiDPI (60fps)**: Gốc tọa độ `(0, 0)` ở góc dưới-trái, trục `Y` hướng lên (`0 → W`), hình tròn thật giữ tỉ lệ 1:1, thước mm thích ứng, lưới 100 mm / 500 mm (tự bật lưới 1 mm khi zoom sâu), Minimap toàn tấm vải, tô màu theo `set_id` hoặc `piece_id`, cô lập từng bộ rập, lớp phủ **0.5 mm Safety Halo**, và nút **Tightest Gap** phóng to thẳng vào cặp mảnh sát nhau nhất.
- **Live Optimization & A/B Compare**: Chọn bộ mẫu sẵn trong `web/samples/` (hoặc 1000 bộ trong `data/ITHackathon/train/` hay kéo-thả file JSON), chọn chiến lược (`Auto`, `Fast`, `Block Tiling`, `Deep GLS`), xem đồ thị `% Utilization` & `n` trực tiếp, dừng sớm giữ lời giải tốt nhất (`Stop (Keep Best)`), và so sánh A/B trong bảng **Run History**.
- **Verify & Audit Tab**: Upload bất kỳ cặp `(input.json, output.json)` hoặc nhấn **Load Demo Error Case** để kiểm định độc lập; mọi điểm vi phạm (`OVERLAP`, `CLEARANCE_VIOLATION`, `OUT_OF_BOUNDS`, `FLIPPED_PIECE`, `INCOMPLETE_SET`) hiện marker đỏ nhấp nháy — click vào dòng lỗi sẽ tự động pan & zoom tới đúng tọa độ lỗi.
- **Export chuẩn BTC**: Tải xuống file JSON kết quả đúng schema nộp bài (`{"placements": [...]}`) và file SVG độ nét cao.
