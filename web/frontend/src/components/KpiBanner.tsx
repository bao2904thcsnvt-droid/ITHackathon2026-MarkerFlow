import React from 'react';
import {
  AlertTriangle,
  CheckCircle2,
  Clock,
  Crosshair,
  Gauge,
  Layers,
  Loader2,
  Scissors,
} from 'lucide-react';
import type { CheckResult, InputSummary } from '../types';
import { formatArea } from '../utils/cadMath';

interface KpiBannerProps {
  summary: InputSummary | null;
  checkResult: CheckResult | null;
  liveN: number;
  liveUtilization: number;
  liveWasteArea: number;
  liveStage: string;
  elapsedMs: number;
  isSolving: boolean;
  onZoomTightestGap: () => void;
}

export const KpiBanner: React.FC<KpiBannerProps> = ({
  summary,
  checkResult,
  liveN,
  liveUtilization,
  liveWasteArea,
  liveStage,
  elapsedMs,
  isSolving,
  onZoomTightestGap,
}) => {
  const nVal = checkResult ? checkResult.n : liveN;
  const nMax = summary?.n_max ?? 0;
  const nMaxLabel = summary ? String(summary.n_max) : '—'; // BUG-15: n_max = 0 is a real value
  const utilPct = (checkResult ? checkResult.utilization : liveUtilization) * 100;
  const wasteArea = checkResult
    ? checkResult.waste_area
    : liveWasteArea || (summary?.fabric_area ?? 0);
  const minClearance = checkResult?.min_clearance_mm ?? null;
  const rigidErr = checkResult?.max_rigid_error_mm ?? null;
  const hasTightest = Boolean(checkResult?.tightest_gap);

  const clearanceOk = minClearance !== null && minClearance >= 1.0 - 1e-6;
  const nPct = nMax > 0 ? Math.min(100, (nVal / nMax) * 100) : 0;

  return (
    <div className="grid grid-cols-2 md:grid-cols-6 gap-2 px-3 py-2 border-b shrink-0 bg-white dark:bg-[#0e1522] border-slate-300 dark:border-[#1e2d42] text-slate-900 dark:text-slate-100">
      {/* 1. Verification Status Badge */}
      <div
        className="flex items-center gap-2.5 rounded-lg border px-2.5 py-1.5 bg-slate-50 dark:bg-[#131c2c]"
        style={{
          borderColor: checkResult
            ? checkResult.valid
              ? 'rgba(16, 185, 129, 0.45)'
              : 'rgba(244, 63, 94, 0.55)'
            : undefined,
        }}
      >
        {isSolving ? (
          <Loader2 className="w-5 h-5 text-cyan-400 animate-spin shrink-0" />
        ) : checkResult ? (
          checkResult.valid ? (
            <CheckCircle2 className="w-5 h-5 text-emerald-400 shrink-0" />
          ) : (
            <AlertTriangle className="w-5 h-5 text-rose-400 shrink-0" />
          )
        ) : (
          <Scissors className="w-5 h-5 text-cyan-400 opacity-75 shrink-0" />
        )}
        <div className="min-w-0">
          <div className="text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
            Verification
          </div>
          <div className="font-mono-cad text-xs font-bold truncate">
            {isSolving ? (
              <span className="text-cyan-700 dark:text-cyan-400">SOLVING · {liveStage || 'init'}</span>
            ) : checkResult ? (
              checkResult.valid ? (
                <span className="text-emerald-700 dark:text-emerald-400">VALID ✓</span>
              ) : (
                <span className="text-rose-700 dark:text-rose-400">
                  INVALID ({checkResult.errors.length})
                </span>
              )
            ) : (
              <span className="opacity-70">READY</span>
            )}
          </div>
        </div>
      </div>

      {/* 2. Complete Sets n vs n_max */}
      <div
        className="rounded-lg border px-2.5 py-1.5"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div className="flex items-center justify-between text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          <span className="flex items-center gap-1">
            <Layers className="w-3 h-3 text-amber-400" />
            Sets (n)
          </span>
          <span className="font-mono-cad">max {nMaxLabel}</span>
        </div>
        <div className="flex items-baseline gap-1.5 mt-0.5">
          <span className="font-mono-cad text-base font-bold text-amber-600 dark:text-amber-400">{nVal}</span>
          <span className="font-mono-cad text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
            / {nMaxLabel} sets
          </span>
        </div>
        <div className="h-1 w-full rounded-full bg-slate-500/20 mt-1 overflow-hidden">
          <div
            className="h-full rounded-full bg-amber-400 transition-all duration-300"
            style={{ width: `${nPct}%` }}
          />
        </div>
      </div>

      {/* 3. Fabric Utilization % */}
      <div
        className="rounded-lg border px-2.5 py-1.5"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div className="flex items-center gap-1 text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          <Gauge className="w-3 h-3 text-cyan-400" />
          Utilization
        </div>
        <div className="font-mono-cad text-base font-bold text-cyan-700 dark:text-cyan-400 mt-0.5">
          {utilPct.toFixed(2)}%
        </div>
        <div className="h-1 w-full rounded-full bg-slate-500/20 mt-1 overflow-hidden">
          <div
            className="h-full rounded-full bg-cyan-400 transition-all duration-300"
            style={{ width: `${Math.min(100, utilPct)}%` }}
          />
        </div>
      </div>

      {/* 4. Waste Area WA */}
      <div
        className="rounded-lg border px-2.5 py-1.5"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div className="text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          Waste Area (WA)
        </div>
        <div className="font-mono-cad text-sm font-bold mt-1 truncate">
          {formatArea(wasteArea)}{' '}
          <span className="text-[10px] font-normal opacity-65">mm²</span>
        </div>
      </div>

      {/* 5. Min Clearance (mm) with Quick Zoom */}
      <button
        type="button"
        disabled={!hasTightest}
        onClick={onZoomTightestGap}
        className={`text-left rounded-lg border px-2.5 py-1.5 bg-slate-50 dark:bg-[#131c2c] text-slate-900 dark:text-slate-100 transition-colors ${
          hasTightest ? 'hover:border-amber-500 cursor-pointer' : 'cursor-default'
        }`}
        style={{
          borderColor:
            minClearance !== null
              ? clearanceOk
                ? 'rgba(16, 185, 129, 0.45)'
                : 'rgba(244, 63, 94, 0.55)'
              : undefined,
        }}
        title={hasTightest ? 'Click to Zoom directly to the tightest gap pair' : 'Run solver or verifier to measure clearance'}
      >
        <div className="flex items-center justify-between text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          <span>Min Clearance</span>
          {hasTightest && <Crosshair className="w-3 h-3 text-amber-400" />}
        </div>
        <div
          className={`font-mono-cad text-sm font-bold mt-1 ${
            minClearance === null
              ? 'opacity-60'
              : clearanceOk
                ? 'text-emerald-700 dark:text-emerald-400'
                : 'text-rose-700 dark:text-rose-400'
          }`}
        >
          {minClearance !== null ? `${minClearance.toFixed(4)} mm` : '—'}
        </div>
      </button>

      {/* 6. Runtime & Rigid Precision */}
      <div
        className="rounded-lg border px-2.5 py-1.5"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div className="flex items-center gap-1 text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          <Clock className="w-3 h-3" />
          Runtime
        </div>
        <div className="font-mono-cad text-sm font-bold mt-0.5">
          {elapsedMs > 0 ? `${elapsedMs.toLocaleString('en-US')} ms` : '—'}
        </div>
        <div
          className={`font-mono-cad text-[9.5px] truncate ${
            rigidErr !== null && rigidErr > 1e-6 ? 'text-rose-600 dark:text-rose-400 font-semibold' : ''
          }`}
          style={{ color: rigidErr !== null && rigidErr > 1e-6 ? undefined : 'var(--cad-text-muted)' }}
        >
          Rigid err: {rigidErr !== null ? `${rigidErr.toExponential(2)} mm` : '—'}
        </div>
      </div>
    </div>
  );
};
