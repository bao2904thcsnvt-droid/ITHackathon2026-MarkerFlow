# Hồ sơ Minh bạch AI, Bảo vệ Dữ liệu & Tuân thủ Pháp lý (`docs/AI_DISCLOSURE_AND_COMPLIANCE.md`)

Tài liệu này phục vụ đánh giá trực tiếp **Tiêu chí 6 — AI có trách nhiệm & tuân thủ (10 điểm, tiêu chí phụ ưu tiên #3 theo Điều 16)**, tuân thủ nghiêm ngặt **Điều 10** (*Sử dụng công cụ AI và tài nguyên của bên thứ ba*) và **Điều 11** (*Dữ liệu sử dụng trong sản phẩm dự thi*) của **Thể lệ Cuộc thi IT Hackathon 2026** (ban hành kèm Kế hoạch 08-KH/ĐTN-CNTT).

---

## 1. Khai báo Trung thực việc Sử dụng Công cụ AI (Điều 10.1 & 10.2)

Đội thi khai báo minh bạch mọi công cụ AI hỗ trợ được sử dụng trong quá trình phát triển sản phẩm Vòng loại **MarkerFlow**:

| Công cụ AI | Phạm vi sử dụng | Mục đích cụ thể | Cơ chế kiểm soát & chịu trách nhiệm của thành viên đội |
| :--- | :--- | :--- | :--- |
| **Google Antigravity (Gemini models)** | Hỗ trợ lập trình, viết test tự động, tối ưu thuật toán C++20, dựng giao diện React/FastAPI và soạn tài liệu kỹ thuật | Tăng tốc phát triển song song 3 phân hệ (`core/`, `checker/`, `web/`), sinh bộ 25 ca biên hình học tổng hợp, phân tích bottleneck hiệu năng | Thành viên đội kiểm duyệt 100% mã nguồn, hiểu rõ công thức hình học vector (Procrustes rigid-fit, GJK/SAT, Ear-Clipping, GLS), và xác thực độc lập trên 1,000 bộ `train/` + 25 ca biên + đối chiếu trực tiếp web BTC (`0` vi phạm). |

- **Khẳng định kiến trúc khi vận hành (Runtime):** Bản thân sản phẩm **MarkerFlow** (`build/solver`, `checker/`, `web/`) **KHÔNG gọi bất kỳ LLM hay API AI đám mây nào khi chạy**. Toàn bộ quá trình tối ưu sơ đồ cắt vải sử dụng động cơ tối ưu tổ hợp & hình học xác định (deterministic C++20: Mated Super-Pairs + Periodic Interlocking Tiling + Sparrow-style Guided Local Search), đảm bảo kết quả giải thích được, tái lập được (`--seed`), và không có rủi ro "ảo giác hình học".

---

## 2. Tuân thủ Luật Trí tuệ nhân tạo số 134/2025/QH15 (Điều 10.3)

| Yêu cầu theo Điều 10.3 Thể lệ | Cách MarkerFlow triển khai thực tế trong sản phẩm |
| :--- | :--- |
| **Không gây hại, không thao túng hành vi, không xâm phạm quyền lợi hợp pháp** | Hệ thống chỉ giải bài toán tối ưu cắt vải hình học 2D giúp giảm phế phẩm vải và chi phí sản xuất cho doanh nghiệp may mặc. |
| **Thông báo rõ & gắn nhãn minh bạch nội dung do hệ thống tự động tạo ra** | Giao diện **MarkerFlow Studio** gắn sẵn nút **`AI & Privacy`** trên thanh tiêu đề và thông báo rõ sơ đồ sinh ra là **gợi ý tối ưu tự động** kèm thông số xác thực toán học độc lập (`VALID/INVALID`, `min_clearance_mm`, `max_rigid_error_mm`). |
| **Cơ chế giám sát, can thiệp của con người (Human-in-the-Loop)** | Kỹ sư tổ cắt toàn quyền: (1) chọn chế độ xoay (`360° Liên tục` hoặc `90° Trực giao giữ canh vải`), (2) đặt ngưỡng thời gian hoặc bấm **Stop (Keep Best)** bất cứ lúc nào, (3) soi kính lúp **Tightest Gap** & lớp phủ an toàn `0.5 mm` ở mức vi mô `1 mm`, (4) tự kiểm định lại ở tab **Verify & Audit** trước khi xuất lệnh cắt. |
| **Không tạo nội dung giả mạo / deepfake** | Sản phẩm không xử lý hay sinh hình ảnh/giọng nói con người. |

---

## 3. Bảo vệ Dữ liệu Cá nhân & Bảo mật Dữ liệu Doanh nghiệp / NTT (Điều 10.4 & Điều 11)

Tuân thủ **Luật Bảo vệ Dữ liệu Cá nhân số 91/2025/QH15** và **Nghị định 356/2025/NĐ-CP**:

1. **Zero PII (Không thu thập dữ liệu cá nhân):**
   - MarkerFlow Studio **không yêu cầu đăng nhập, không thu thập tên, email, số điện thoại, định danh hay cookie theo dõi**.
   - Nếu ở phiên bản mở rộng thương mại trong tương lai cần quản lý tài khoản tổ cắt, hệ thống tuân thủ nguyên tắc tối thiểu hóa dữ liệu và cơ chế thông báo + lấy sự đồng ý tường minh trước khi thu thập (Điều 11.3).
2. **Bảo mật tuyệt đối rập thiết kế của doanh nghiệp / Nhà tài trợ (PPJ Group) — Điều 10.4:**
   - Toàn bộ Solver C++20, Exact Checker và giao diện Web CAD **chạy 100% Offline trên máy trạm cục bộ** (tắt Wi-Fi vẫn chạy đủ font chữ, icon, tính toán và xuất file, **0 request ra Internet/CDN**).
   - File JSON rập thiết kế đầu vào của doanh nghiệp **không bao giờ được gửi ra máy chủ bên ngoài hay nạp vào công cụ AI bên thứ ba**.
3. **Nguồn dữ liệu hợp pháp 100% (Điều 11.1 & 11.2):**
   - Chỉ sử dụng: (a) bộ dữ liệu 1,000 sơ đồ rập chính thức do BTC cung cấp (`https://github.com/miqua2308/ITHackathon.git`), (b) thông số kiểm chứng từ trang demo BTC (`https://it-hackathon-2026.vercel.app/`), và (c) 25 ca biên hình học tổng hợp do đội tự sinh bằng thuật toán (`tests/generate_synthetic.py`).
   - Tuyệt đối không scraping mạng xã hội, không dùng dữ liệu cá nhân hay dữ liệu không rõ nguồn gốc.

---

## 4. An toàn, Công bằng & Không thiên lệch

- **An toàn kỹ thuật (0% sai sót khe dao cắt):** Mọi lời giải phải vượt qua 2 lớp kiểm chứng vector chính xác độc lập (C++20 `verifier.cpp` nội bộ và `checker/exact_checker.py` + `build/checker_bin` độc lập) với biên an toàn khe cắt `>= 1.0002 mm` (gấp 200x sai số $\varepsilon = 10^{-6}\text{ mm}$).
- **Công bằng thi đấu:** Solver đọc động `L, W` và hình học từ JSON đầu vào, hoàn toàn **không nhận diện tên file, mã băm hay bố cục dựng sẵn**, không truy cập mạng khi chạy.
- **Tuân thủ giấy phép bên thứ ba:** Toàn bộ thư viện mã nguồn mở và tài nguyên font/icon được kê khai đầy đủ tại [`THIRD_PARTY_LICENSES.md`](../THIRD_PARTY_LICENSES.md).
