import React, { useState } from 'react';
import { ArrowRight, CheckCircle2, Eye, GitCompare, XCircle } from 'lucide-react';
import type { RunHistoryItem } from '../types';
import { formatArea } from '../utils/cadMath';

interface RunHistoryPanelProps {
  history: RunHistoryItem[];
  activeJobId: string | null;
  onSelectRun: (run: RunHistoryItem) => void;
}

export const RunHistoryPanel: React.FC<RunHistoryPanelProps> = ({
  history,
  activeJobId,
  onSelectRun,
}) => {
  const [compareA, setCompareA] = useState<string | null>(null);
  const [compareB, setCompareB] = useState<string | null>(null);

  const runA = history.find((h) => h.id === compareA) ?? null;
  const runB = history.find((h) => h.id === compareB) ?? null;

  if (history.length === 0) {
    return (
      <div className="flex items-center justify-center h-full text-xs" style={{ color: 'var(--cad-text-muted)' }}>
        Completed solver runs appear here for instant reload and A/B strategy comparison (e.g. Fast vs Block vs Deep GLS).
      </div>
    );
  }

  const deltaN =
    runA && runB ? (runB.checkResult?.n ?? 0) - (runA.checkResult?.n ?? 0) : 0;
  const deltaUtil =
    runA && runB
      ? ((runB.checkResult?.utilization ?? 0) - (runA.checkResult?.utilization ?? 0)) * 100
      : 0;
  const deltaWaste =
    runA && runB
      ? (runB.checkResult?.waste_area ?? 0) - (runA.checkResult?.waste_area ?? 0)
      : 0;
  const deltaTime = runA && runB ? runB.elapsedMs - runA.elapsedMs : 0;

  return (
    <div className="flex flex-col h-full gap-2">
      {/* A/B Comparison Strip */}
      {runA && runB && (
        <div
          className="flex flex-wrap items-center justify-between gap-2 rounded-lg border border-cyan-500/40 bg-cyan-500/10 px-3 py-1.5 text-[11px] shrink-0"
        >
          <div className="flex items-center gap-2 font-semibold">
            <GitCompare className="w-3.5 h-3.5 text-cyan-600 dark:text-cyan-400" />
            <span>
              A: <code className="font-mono-cad text-cyan-700 dark:text-cyan-300">{runA.strategy}·{runA.rotationMode === 'ortho90' ? '90°' : '360°'}</code> (n=
              {runA.checkResult?.n ?? 0})
            </span>
            <ArrowRight className="w-3.5 h-3.5 opacity-60" />
            <span>
              B: <code className="font-mono-cad text-amber-700 dark:text-amber-300">{runB.strategy}·{runB.rotationMode === 'ortho90' ? '90°' : '360°'}</code> (n=
              {runB.checkResult?.n ?? 0})
            </span>
          </div>
          <div className="flex items-center gap-3 font-mono-cad text-[11px]">
            <span className={deltaN >= 0 ? 'text-emerald-700 dark:text-emerald-400 font-bold' : 'text-rose-700 dark:text-rose-400 font-bold'}>
              Δn: {deltaN >= 0 ? `+${deltaN}` : deltaN}
            </span>
            <span className={deltaUtil >= 0 ? 'text-emerald-700 dark:text-emerald-400' : 'text-rose-700 dark:text-rose-400'}>
              ΔUtil: {deltaUtil >= 0 ? `+${deltaUtil.toFixed(2)}%` : `${deltaUtil.toFixed(2)}%`}
            </span>
            <span className={deltaWaste <= 0 ? 'text-emerald-700 dark:text-emerald-400' : 'text-rose-700 dark:text-rose-400'}>
              ΔWA: {deltaWaste <= 0 ? `${formatArea(deltaWaste)}` : `+${formatArea(deltaWaste)}`} mm²
            </span>
            <span style={{ color: 'var(--cad-text-muted)' }}>
              Δt: {deltaTime >= 0 ? `+${deltaTime}` : deltaTime} ms
            </span>
            {(runA.label !== runB.label ||
              runA.summary.L !== runB.summary.L ||
              runA.summary.W !== runB.summary.W) && (
              <span
                className="px-1.5 py-0.5 rounded border border-amber-500/60 bg-amber-500/15 text-amber-700 dark:text-amber-300 font-semibold"
                title="A and B were run on different inputs; deltas are not comparable"
              >
                Different inputs
              </span>
            )}
          </div>
        </div>
      )}

      {/* History Table */}
      <div className="flex-1 overflow-auto">
        <table className="w-full text-left border-collapse text-[11px]">
          <thead
            className="sticky top-0 text-[10px] uppercase tracking-wider"
            style={{
              backgroundColor: 'var(--cad-panel)',
              color: 'var(--cad-text-muted)',
            }}
          >
            <tr className="border-b" style={{ borderColor: 'var(--cad-border)' }}>
              <th className="py-1 px-2">Time</th>
              <th className="py-1 px-2">Input</th>
              <th className="py-1 px-2">Rot</th>
              <th className="py-1 px-2">Strategy</th>
              <th className="py-1 px-2">Engine</th>
              <th className="py-1 px-2">Valid</th>
              <th className="py-1 px-2 text-right">Sets n</th>
              <th className="py-1 px-2 text-right">Util %</th>
              <th className="py-1 px-2 text-right">Waste mm²</th>
              <th className="py-1 px-2 text-right">Min Gap</th>
              <th className="py-1 px-2 text-right">Runtime</th>
              <th className="py-1 px-2 text-right">Actions / A-B</th>
            </tr>
          </thead>
          <tbody className="font-mono-cad">
            {history.map((run) => {
              const chk = run.checkResult;
              const isActive = run.id === activeJobId;
              const isA = compareA === run.id;
              const isB = compareB === run.id;
              return (
                <tr
                  key={run.id}
                  className={`border-b transition ${
                    isActive ? 'bg-cyan-500/10' : 'hover:bg-slate-500/10'
                  }`}
                  style={{ borderColor: 'var(--cad-border-subtle)' }}
                >
                  <td className="py-1 px-2 opacity-75">{run.timestamp}</td>
                  <td className="py-1 px-2 font-sans font-medium max-w-[160px] truncate" title={run.label}>
                    {run.label}
                  </td>
                  <td className="py-1 px-2 whitespace-nowrap">
                    <span
                      className={`px-1.5 py-0.5 rounded text-[10px] font-semibold ${
                        run.rotationMode === 'ortho90'
                          ? 'bg-emerald-500/20 text-emerald-700 dark:text-emerald-400'
                          : 'bg-cyan-500/20 text-cyan-700 dark:text-cyan-400'
                      }`}
                    >
                      {run.rotationMode === 'ortho90' ? '90°' : '360°'}
                    </span>
                  </td>
                  <td className="py-1 px-2">
                    <span className="px-1.5 py-0.5 rounded bg-slate-500/20 text-[10px]">
                      {run.strategy}
                    </span>
                  </td>
                  <td className="py-1 px-2 text-[10px] opacity-80">{run.engine}</td>
                  <td className="py-1 px-2">
                    {chk?.valid ? (
                      <span className="inline-flex items-center gap-1 text-emerald-400">
                        <CheckCircle2 className="w-3 h-3" /> VALID{run.status === 'stopped' ? ' · STOPPED' : ''}
                      </span>
                    ) : (
                      <span className="inline-flex items-center gap-1 text-rose-400">
                        <XCircle className="w-3 h-3" /> INVALID{run.status === 'stopped' ? ' · STOPPED' : ''}
                      </span>
                    )}
                  </td>
                  <td className="py-1 px-2 text-right font-bold text-amber-400">
                    {chk?.n ?? 0}/{run.summary.n_max}
                  </td>
                  <td className="py-1 px-2 text-right text-cyan-400">
                    {((chk?.utilization ?? 0) * 100).toFixed(2)}%
                  </td>
                  <td className="py-1 px-2 text-right">
                    {formatArea(chk?.waste_area ?? 0)}
                  </td>
                  <td className="py-1 px-2 text-right">
                    {chk?.min_clearance_mm != null ? `${chk.min_clearance_mm.toFixed(3)}` : '—'}
                  </td>
                  <td className="py-1 px-2 text-right">{run.elapsedMs} ms</td>
                  <td className="py-1 px-2 text-right">
                    <div className="inline-flex items-center gap-1">
                      <button
                        type="button"
                        onClick={() => onSelectRun(run)}
                        className="inline-flex items-center gap-0.5 rounded border px-1.5 py-0.5 text-[10px] hover:border-cyan-400 hover:text-cyan-400"
                        style={{ borderColor: 'var(--cad-border)' }}
                        title="Load this run onto the CAD Canvas"
                      >
                        <Eye className="w-2.5 h-2.5" />
                        View
                      </button>
                      <button
                        type="button"
                        onClick={() => setCompareA(isA ? null : run.id)}
                        className={`rounded border px-1.5 py-0.5 text-[10px] font-bold ${
                          isA
                            ? 'border-cyan-400 bg-cyan-500/25 text-cyan-300'
                            : 'opacity-65 hover:opacity-100'
                        }`}
                        style={{ borderColor: isA ? undefined : 'var(--cad-border)' }}
                        title="Select as Run A for A/B comparison"
                      >
                        A
                      </button>
                      <button
                        type="button"
                        onClick={() => setCompareB(isB ? null : run.id)}
                        className={`rounded border px-1.5 py-0.5 text-[10px] font-bold ${
                          isB
                            ? 'border-amber-400 bg-amber-500/25 text-amber-300'
                            : 'opacity-65 hover:opacity-100'
                        }`}
                        style={{ borderColor: isB ? undefined : 'var(--cad-border)' }}
                        title="Select as Run B for A/B comparison"
                      >
                        B
                      </button>
                    </div>
                  </td>
                </tr>
              );
            })}
          </tbody>
        </table>
      </div>
    </div>
  );
};
