import React, { useEffect } from 'react';
import { CheckCircle2, Lock, Scale, ShieldCheck, X } from 'lucide-react';

interface ComplianceModalProps {
  open: boolean;
  onClose: () => void;
  deploymentMode?: 'vercel' | 'local';
}

export const ComplianceModal: React.FC<ComplianceModalProps> = ({ open, onClose, deploymentMode }) => {
  const isCloud = deploymentMode === 'vercel';
  useEffect(() => {
    if (!open) return;
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.key === 'Escape') onClose();
    };
    window.addEventListener('keydown', onKeyDown);
    return () => window.removeEventListener('keydown', onKeyDown);
  }, [open, onClose]);

  if (!open) return null;

  return (
    <div
      className="fixed inset-0 z-50 flex items-center justify-center bg-slate-950/70 backdrop-blur-sm p-4"
      onClick={onClose}
    >
      <div
        role="dialog"
        aria-modal="true"
        aria-labelledby="compliance-modal-title"
        className="w-full max-w-2xl rounded-xl border shadow-2xl overflow-hidden bg-white dark:bg-[#0e1522] border-slate-300 dark:border-[#1e2d42] text-slate-900 dark:text-slate-100"
        onClick={(e) => e.stopPropagation()}
      >
        <div className="flex items-center justify-between px-4 py-3 border-b border-slate-200 dark:border-[#1e2d42]">
          <div className="flex items-center gap-2">
            <ShieldCheck className="w-5 h-5 text-emerald-500" />
            <div>
              <h2 id="compliance-modal-title" className="text-sm font-bold">
                Minh bạch AI, Bảo vệ Dữ liệu &amp; Tuân thủ Pháp lý (Điều 10–11, Tiêu chí 6)
              </h2>
              <p className="text-[11px] opacity-70">
                IT Hackathon 2026 — Luật Trí tuệ nhân tạo 134/2025/QH15 &amp; Luật Bảo vệ DLCN 91/2025/QH15
              </p>
            </div>
          </div>
          <button
            type="button"
            onClick={onClose}
            className="rounded-md p-1 opacity-70 hover:opacity-100 hover:bg-slate-200/50 dark:hover:bg-slate-800"
          >
            <X className="w-4 h-4" />
          </button>
        </div>

        <div className="p-4 space-y-3 text-xs leading-relaxed max-h-[75vh] overflow-y-auto">
          <div className="rounded-lg border border-emerald-500/40 bg-emerald-500/10 p-3 space-y-1">
            <div className="flex items-center gap-1.5 font-bold text-emerald-700 dark:text-emerald-400">
              <Lock className="w-4 h-4" />
              {isCloud
                ? 'Cloud Demo Container • Zero PII • Bảo mật Rập Doanh nghiệp'
                : '100% Offline Local Execution • Zero PII • Bảo mật Rập Doanh nghiệp'}
            </div>
            <p className="opacity-90">
              {isCloud ? (
                <>
                  Bạn đang dùng bản demo Cloud: file được xử lý trong container tạm (stateless, chỉ lưu ở{' '}
                  <code>/tmp</code> trong lúc chạy, không có database, không gọi API AI bên thứ ba). Bản dành cho
                  nhà máy chạy <strong>100% offline on-premise</strong> trên máy trạm.{' '}
                </>
              ) : (
                <>MarkerFlow Studio chạy hoàn toàn cục bộ trên máy trạm (0 kết nối internet/CDN khi vận hành). </>
              )}
              Hệ thống <strong>không thu thập dữ liệu cá nhân (Zero PII)</strong> và tuyệt đối{' '}
              <strong>không gửi file rập thiết kế bí mật của doanh nghiệp / Nhà tài trợ (PPJ Group)</strong>{' '}
              ra bất kỳ API AI bên ngoài nào (tuân thủ Điều 10.4 &amp; Điều 11.3).
            </p>
          </div>

          <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
            <div
              className="rounded-lg border p-3 space-y-1.5"
              style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border-subtle)' }}
            >
              <div className="flex items-center gap-1.5 font-semibold text-cyan-600 dark:text-cyan-400">
                <CheckCircle2 className="w-4 h-4" />
                Gắn nhãn Minh bạch &amp; Giám sát Con người
              </div>
              <ul className="list-disc pl-4 space-y-1 opacity-85 text-[11.5px]">
                <li>
                  Sơ đồ cắt vải là <strong>gợi ý tối ưu tự động</strong> sinh bởi động cơ hình học C++20
                  (Mated-Pairs + Block Interlocking + Guided Local Search), không dùng mô hình hộp đen tạo sai số.
                </li>
                <li>
                  <strong>Human-in-the-Loop:</strong> Kỹ sư tổ cắt trực tiếp chọn chế độ xoay (360° Liên tục
                  hoặc 90° Canh vải), dừng sớm, soi khe dao cắt 1.0 mm ở mức vi mô và duyệt trước khi xuất máy cắt.
                </li>
                <li>
                  Cổng kiểm chứng toán học độc lập (IEEE-754 double, ε = 10⁻⁶ mm) đảm bảo 0% ảo giác hình học.
                </li>
              </ul>
            </div>

            <div
              className="rounded-lg border p-3 space-y-1.5"
              style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border-subtle)' }}
            >
              <div className="flex items-center gap-1.5 font-semibold text-cyan-600 dark:text-cyan-400">
                <Scale className="w-4 h-4" />
                Khai báo Công cụ AI &amp; Giấy phép Mã nguồn mở
              </div>
              <ul className="list-disc pl-4 space-y-1 opacity-85 text-[11.5px]">
                <li>
                  <strong>Khai báo trung thực (Điều 10.1):</strong> Đội có sử dụng trợ lý lập trình AI trong
                  quá trình phát triển phần mềm, kiểm thử và tài liệu; toàn bộ mã nguồn được thành viên kiểm duyệt,
                  hiểu rõ và kiểm chứng thực nghiệm trên 1,000 bộ dữ liệu thật + 25 ca biên.
                </li>
                <li>
                  <strong>Dữ liệu hợp pháp (Điều 11.1):</strong> Chỉ dùng dataset chính thức do BTC/NTT cung cấp
                  và 25 ca biên tổng hợp tự sinh (synthetic data).
                </li>
                <li>
                  <strong>Giấy phép:</strong> Toàn bộ thư viện (C++20 stdlib, Python stdlib, FastAPI/MIT,
                  React/MIT, Vite/MIT, Tailwind/MIT, Lucide/ISC, Fontsource/OFL) được kê khai đầy đủ tại{' '}
                  <code>THIRD_PARTY_LICENSES.md</code>.
                </li>
              </ul>
            </div>
          </div>
        </div>

        <div className="flex items-center justify-between px-4 py-2.5 border-t border-slate-200 dark:border-[#1e2d42] text-[11px]">
          <span className="opacity-70">
            Xem chi tiết đầy đủ tại <code>docs/AI_DISCLOSURE_AND_COMPLIANCE.md</code> &amp;{' '}
            <code>THIRD_PARTY_LICENSES.md</code>
          </span>
          <button
            type="button"
            onClick={onClose}
            className="rounded-md bg-cyan-500 px-3 py-1 font-semibold text-slate-950 hover:bg-cyan-400"
          >
            Đã hiểu
          </button>
        </div>
      </div>
    </div>
  );
};
