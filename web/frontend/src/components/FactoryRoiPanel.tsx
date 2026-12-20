import React, { useState } from 'react';
import { Factory, Leaf, TrendingUp } from 'lucide-react';
import type { CheckResult, InputSummary } from '../types';

interface FactoryRoiPanelProps {
  summary: InputSummary | null;
  checkResult: CheckResult | null;
  liveUtilization: number;
}

function formatVnd(amount: number): string {
  if (amount >= 1_000_000_000) return `${(amount / 1_000_000_000).toFixed(2)} tỷ đ`;
  if (amount >= 1_000_000) return `${(amount / 1_000_000).toFixed(1)} triệu đ`;
  return `${Math.round(amount).toLocaleString('en-US')} đ`;
}

export const FactoryRoiPanel: React.FC<FactoryRoiPanelProps> = ({
  summary,
  checkResult,
  liveUtilization,
}) => {
  // Configurable factory parameters tailored for industrial garment lines (e.g., PPJ Group)
  const [baselinePct, setBaselinePct] = useState<number>(68);
  const [pricePerSqmVnd, setPricePerSqmVnd] = useState<number>(120_000);
  const [tablesPerMonth, setTablesPerMonth] = useState<number>(500);

  const activeUtil = checkResult ? checkResult.utilization : liveUtilization;
  const activePct = activeUtil * 100;
  const fabricSqmPerTable = summary ? summary.fabric_area / 1_000_000 : 9.0; // 6000x1500 mm = 9 m^2
  const rollWidthM = summary ? summary.W / 1000 : 1.5;

  // Equivalent fabric saved per table to produce the SAME number of garment sets:
  // If baseline achieves U0 and MarkerFlow achieves U1 > U0, relative fabric reduction = (1 - U0/U1).
  // BUG-20: signed gain (red when below baseline); savings stay >= 0
  const gainPts = activePct - baselinePct;
  const relSavingRatio = activePct > baselinePct && activePct > 0 ? 1 - baselinePct / activePct : 0;
  const savedSqmPerTable = fabricSqmPerTable * relSavingRatio;
  const savedLinearMPerTable = rollWidthM > 0 ? savedSqmPerTable / rollWidthM : 0;

  const monthlySavedSqm = savedSqmPerTable * tablesPerMonth;
  const monthlySavedVnd = monthlySavedSqm * pricePerSqmVnd;
  const annualSavedVnd = monthlySavedVnd * 12;
  const annualSavedSqm = monthlySavedSqm * 12;

  return (
    <div className="h-full grid grid-cols-1 lg:grid-cols-12 gap-3 overflow-y-auto pr-1">
      {/* Left: Factory Line Inputs */}
      <div className="lg:col-span-5 space-y-2">
        <div className="flex items-center justify-between">
          <span className="flex items-center gap-1.5 text-[11px] font-semibold">
            <Factory className="w-3.5 h-3.5 text-cyan-400" />
            Factory Line Simulator (PPJ Group / Garment Cutting)
          </span>
          <span className="font-mono-cad text-[10px] opacity-65">
            {fabricSqmPerTable.toFixed(1)} m²/bàn
          </span>
        </div>

        <div className="grid grid-cols-3 gap-2">
          <div>
            <label className="block text-[10px] mb-0.5" style={{ color: 'var(--cad-text-muted)' }}>
              Baseline cũ (%)
            </label>
            <input
              type="number"
              min={30}
              max={90}
              step={1}
              value={baselinePct}
              onChange={(e) => {
                const v = Number(e.target.value);
                if (e.target.value !== '' && Number.isFinite(v)) setBaselinePct(Math.max(0, Math.min(99, v)));
              }}
              className="w-full rounded border px-2 py-1 text-xs font-mono-cad outline-none focus:border-cyan-400"
              style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border)' }}
            />
          </div>
          <div>
            <label className="block text-[10px] mb-0.5" style={{ color: 'var(--cad-text-muted)' }}>
              Giá vải (đ/m²)
            </label>
            <input
              type="number"
              min={20000}
              max={1000000}
              step={10000}
              value={pricePerSqmVnd}
              onChange={(e) => {
                const v = Number(e.target.value);
                if (e.target.value !== '' && Number.isFinite(v)) setPricePerSqmVnd(Math.max(0, v));
              }}
              className="w-full rounded border px-2 py-1 text-xs font-mono-cad outline-none focus:border-cyan-400"
              style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border)' }}
            />
          </div>
          <div>
            <label className="block text-[10px] mb-0.5" style={{ color: 'var(--cad-text-muted)' }}>
              Bàn cắt / tháng
            </label>
            <input
              type="number"
              min={10}
              max={50000}
              step={50}
              value={tablesPerMonth}
              onChange={(e) => {
                const v = Number(e.target.value);
                if (e.target.value !== '' && Number.isFinite(v)) setTablesPerMonth(Math.max(0, Math.round(v)));
              }}
              className="w-full rounded border px-2 py-1 text-xs font-mono-cad outline-none focus:border-cyan-400"
              style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border)' }}
            />
          </div>
        </div>

        <p className="text-[10.5px] leading-snug" style={{ color: 'var(--cad-text-muted)' }}>
          So sánh sơ đồ hiện tại (
          <strong className="font-mono-cad text-cyan-600 dark:text-cyan-400">
            {activePct.toFixed(2)}%
          </strong>
          ) với định mức cũ (<span className="font-mono-cad">{baselinePct}%</span>). Công thức giảm vải
          tương đương cho cùng sản lượng: <span className="font-mono-cad">1 − U₀ / U₁</span>.
        </p>
      </div>

      {/* Right: Real-time Business & ESG Impact Cards */}
      <div className="lg:col-span-7 grid grid-cols-2 sm:grid-cols-4 gap-2 content-start">
        <div
          className="rounded-lg border p-2.5"
          style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border-subtle)' }}
        >
          <div className="flex items-center gap-1 text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
            <TrendingUp className="w-3 h-3 text-emerald-400" />
            Vượt trội định mức
          </div>
          <div
            className={`font-mono-cad text-sm font-bold whitespace-nowrap mt-1 ${
              gainPts < 0 ? 'text-rose-600 dark:text-rose-400' : 'text-emerald-600 dark:text-emerald-400'
            }`}
          >
            {gainPts >= 0 ? '+' : ''}
            {gainPts.toFixed(2)} pts
          </div>
          <div className="font-mono-cad text-[10px] opacity-70 mt-0.5">
            Giảm {(relSavingRatio * 100).toFixed(1)}% vải
          </div>
        </div>

        <div
          className="rounded-lg border p-2.5"
          style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border-subtle)' }}
        >
          <div className="text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
            Tiết kiệm / bàn cắt
          </div>
          <div className="font-mono-cad text-sm font-bold whitespace-nowrap text-cyan-600 dark:text-cyan-400 mt-1">
            {savedSqmPerTable.toFixed(2)} m²
          </div>
          <div className="font-mono-cad text-[10px] opacity-70 mt-0.5">
            ≈ {savedLinearMPerTable.toFixed(2)} m dài (khổ {rollWidthM}m)
          </div>
        </div>

        <div
          className="rounded-lg border p-2.5 border-emerald-500/40 bg-emerald-500/10"
        >
          <div className="text-[10px] text-emerald-700 dark:text-emerald-300 font-medium">
            Tiết kiệm / tháng
          </div>
          <div className="font-mono-cad text-sm font-bold whitespace-nowrap text-emerald-700 dark:text-emerald-400 mt-1">
            {formatVnd(monthlySavedVnd)}
          </div>
          <div className="font-mono-cad text-[10px] opacity-75 mt-0.5">
            {Math.round(monthlySavedSqm).toLocaleString('en-US')} m²/tháng
          </div>
        </div>

        <div
          className="rounded-lg border p-2.5 border-cyan-500/40 bg-cyan-500/10"
        >
          <div className="flex items-center gap-1 text-[10px] text-cyan-700 dark:text-cyan-300 font-medium">
            <Leaf className="w-3 h-3" />
            Tiết kiệm / năm (ESG)
          </div>
          <div className="font-mono-cad text-sm font-bold whitespace-nowrap text-cyan-700 dark:text-cyan-400 mt-1">
            {formatVnd(annualSavedVnd)}
          </div>
          <div className="font-mono-cad text-[10px] opacity-75 mt-0.5">
            -{Math.round(annualSavedSqm).toLocaleString('en-US')} m² vải thừa
          </div>
        </div>
      </div>
    </div>
  );
};
