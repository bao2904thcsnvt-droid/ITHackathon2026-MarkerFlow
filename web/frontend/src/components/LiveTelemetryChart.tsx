import React, { useMemo, useState } from 'react';
import type { ProgressEventData } from '../types';
import { formatArea } from '../utils/cadMath';

interface LiveTelemetryChartProps {
  events: ProgressEventData[];
  nMax: number;
  isDark: boolean;
  isSolving: boolean;
}

export const LiveTelemetryChart: React.FC<LiveTelemetryChartProps> = ({
  events,
  nMax,
  isDark,
  isSolving,
}) => {
  const [hoverIdx, setHoverIdx] = useState<number | null>(null);

  const width = 540;
  const height = 136;
  const padL = 42;
  const padR = 38;
  const padT = 14;
  const padB = 24;
  const plotW = width - padL - padR;
  const plotH = height - padT - padB;

  const { maxT, maxN, utilLine, utilArea, nStepLine, coords } = useMemo(() => {
    if (events.length === 0) {
      return {
        maxT: 5,
        maxN: Math.max(1, nMax),
        utilLine: '',
        utilArea: '',
        nStepLine: '',
        coords: [] as { x: number; yUtil: number; yN: number; ev: ProgressEventData }[],
      };
    }

    const lastT = Math.max(1, events[events.length - 1].ts_ms / 1000);
    const maxTVal = Math.max(2, lastT * 1.05);
    const topN = Math.max(1, nMax, ...events.map((e) => e.n));

    const pts = events.map((ev) => {
      const t = ev.ts_ms / 1000;
      const x = padL + (t / maxTVal) * plotW;
      const yUtil = padT + plotH * (1 - Math.min(1, Math.max(0, ev.utilization)));
      const yN = padT + plotH * (1 - Math.min(1, ev.n / topN));
      return { x, yUtil, yN, ev };
    });

    // Step path for both utilization and n
    let uPath = `M ${pts[0].x.toFixed(1)} ${pts[0].yUtil.toFixed(1)}`;
    let nPath = `M ${pts[0].x.toFixed(1)} ${pts[0].yN.toFixed(1)}`;
    for (let i = 1; i < pts.length; i++) {
      uPath += ` L ${pts[i].x.toFixed(1)} ${pts[i - 1].yUtil.toFixed(1)} L ${pts[i].x.toFixed(1)} ${pts[i].yUtil.toFixed(1)}`;
      nPath += ` L ${pts[i].x.toFixed(1)} ${pts[i - 1].yN.toFixed(1)} L ${pts[i].x.toFixed(1)} ${pts[i].yN.toFixed(1)}`;
    }
    const baseY = padT + plotH;
    const areaPath = `${uPath} L ${pts[pts.length - 1].x.toFixed(1)} ${baseY.toFixed(1)} L ${pts[0].x.toFixed(1)} ${baseY.toFixed(1)} Z`;

    return {
      maxT: maxTVal,
      maxN: topN,
      utilLine: uPath,
      utilArea: areaPath,
      nStepLine: nPath,
      coords: pts,
    };
  }, [events, nMax, plotH, plotW]);

  const hovered = hoverIdx !== null && coords[hoverIdx] ? coords[hoverIdx] : null;
  const latest = coords.length > 0 ? coords[coords.length - 1] : null;
  const shown = hovered ?? latest;

  const axisColor = isDark ? '#334155' : '#cbd5e1';
  const textColor = isDark ? '#94a3b8' : '#475569';

  return (
    <div className="flex flex-col h-full">
      <div className="flex items-center justify-between text-[11px] mb-1 px-1">
        <div className="flex items-center gap-3">
          <span className="font-semibold">Live Optimization Curve</span>
          <span className="flex items-center gap-1 text-[10px] text-cyan-400 font-mono-cad">
            <span className="inline-block w-2.5 h-0.5 bg-cyan-400" /> Util %
          </span>
          <span className="flex items-center gap-1 text-[10px] text-amber-400 font-mono-cad">
            <span className="inline-block w-2.5 h-0.5 bg-amber-400" /> Sets n
          </span>
          {isSolving && (
            <span className="inline-flex items-center gap-1 text-[10px] text-cyan-400">
              <span className="w-1.5 h-1.5 rounded-full bg-cyan-400 animate-ping" />
              Streaming
            </span>
          )}
        </div>
        {shown && (
          <div className="flex items-center gap-2.5 font-mono-cad text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
            <span>t={(shown.ev.ts_ms / 1000).toFixed(2)}s</span>
            <span className="text-amber-400 font-semibold">n={shown.ev.n}</span>
            <span className="text-cyan-400 font-semibold">
              {(shown.ev.utilization * 100).toFixed(2)}%
            </span>
            <span className="hidden xl:inline">WA={formatArea(shown.ev.waste_area)}</span>
            <span className="px-1.5 py-0.2 rounded bg-slate-500/20 text-[9.5px]">
              {shown.ev.stage}
            </span>
          </div>
        )}
      </div>

      <div className="relative flex-1 min-h-0">
        <svg
          viewBox={`0 0 ${width} ${height}`}
          preserveAspectRatio="none"
          className="w-full h-full"
          onMouseLeave={() => setHoverIdx(null)}
          onMouseMove={(e) => {
            if (coords.length === 0) return;
            const rect = e.currentTarget.getBoundingClientRect();
            const relX = ((e.clientX - rect.left) / rect.width) * width;
            let best = 0;
            let bestD = Infinity;
            for (let i = 0; i < coords.length; i++) {
              const d = Math.abs(coords[i].x - relX);
              if (d < bestD) {
                bestD = d;
                best = i;
              }
            }
            setHoverIdx(best);
          }}
        >
          <defs>
            <linearGradient id="utilFillGrad" x1="0" y1="0" x2="0" y2="1">
              <stop offset="0%" stopColor="#06b6d4" stopOpacity="0.28" />
              <stop offset="100%" stopColor="#06b6d4" stopOpacity="0.02" />
            </linearGradient>
          </defs>

          {/* Horizontal gridlines */}
          {[0, 0.25, 0.5, 0.75, 1].map((frac) => {
            const y = padT + plotH * (1 - frac);
            return (
              <g key={frac}>
                <line
                  x1={padL}
                  y1={y}
                  x2={padL + plotW}
                  y2={y}
                  stroke={axisColor}
                  strokeOpacity="0.4"
                  strokeDasharray={frac === 0 ? undefined : '2 3'}
                />
                <text
                  x={padL - 5}
                  y={y + 3}
                  textAnchor="end"
                  fontSize="9"
                  fill={textColor}
                  fontFamily="JetBrains Mono, monospace"
                >
                  {Math.round(frac * 100)}%
                </text>
                {frac === 0 || frac === 0.5 || frac === 1 ? (
                  <text
                    x={padL + plotW + 5}
                    y={y + 3}
                    textAnchor="start"
                    fontSize="9"
                    fill="#f59e0b"
                    fontFamily="JetBrains Mono, monospace"
                  >
                    {Math.round(frac * maxN)}
                  </text>
                ) : null}
              </g>
            );
          })}

          {/* X-axis time ticks */}
          {[0, 0.25, 0.5, 0.75, 1].map((frac) => {
            const x = padL + plotW * frac;
            return (
              <text
                key={frac}
                x={x}
                y={height - 6}
                textAnchor="middle"
                fontSize="9"
                fill={textColor}
                fontFamily="JetBrains Mono, monospace"
              >
                {(frac * maxT).toFixed(1)}s
              </text>
            );
          })}

          {/* Series */}
          {coords.length > 0 ? (
            <>
              <path d={utilArea} fill="url(#utilFillGrad)" />
              <path d={utilLine} fill="none" stroke="#06b6d4" strokeWidth="2" />
              <path
                d={nStepLine}
                fill="none"
                stroke="#f59e0b"
                strokeWidth="1.6"
                strokeDasharray="4 2"
              />
              {/* Jump nodes */}
              {coords.map((pt, i) => {
                const isJump = i === 0 || pt.ev.n > coords[i - 1].ev.n;
                if (!isJump && i !== coords.length - 1) return null;
                return (
                  <circle
                    key={i}
                    cx={pt.x}
                    cy={pt.yUtil}
                    r={hoverIdx === i ? 4 : 2.6}
                    fill="#06b6d4"
                    stroke={isDark ? '#0e1522' : '#ffffff'}
                    strokeWidth="1.2"
                  />
                );
              })}
              {/* Hover guide line */}
              {hovered && (
                <line
                  x1={hovered.x}
                  y1={padT}
                  x2={hovered.x}
                  y2={padT + plotH}
                  stroke="#94a3b8"
                  strokeWidth="1"
                  strokeDasharray="2 2"
                />
              )}
            </>
          ) : (
            <text
              x={padL + plotW * 0.5}
              y={padT + plotH * 0.5}
              textAnchor="middle"
              fontSize="11"
              fill={textColor}
            >
              Run solver to stream real-time utilization &amp; set-count telemetry
            </text>
          )}
        </svg>
      </div>
    </div>
  );
};
