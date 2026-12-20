import React from 'react';
import {
  Ban,
  Compass,
  Grid,
  Lock,
  Maximize,
  RotateCw,
  Scissors,
  Sparkles,
} from 'lucide-react';
import type { InputSummary } from '../types';

interface ConstraintsPanelProps {
  summary: InputSummary | null;
}

export const ConstraintsPanel: React.FC<ConstraintsPanelProps> = ({ summary }) => {
  const activeModules = [
    {
      icon: Scissors,
      label: 'Knife Kerf Clearance',
      value: '>= 1.000 mm',
      detail: 'Exact pairwise polygon & circle distance',
    },
    {
      icon: RotateCw,
      label: 'Rotation Freedom',
      value: '[0°, 360°) Free',
      detail: 'Continuous arbitrary orientation',
    },
    {
      icon: Ban,
      label: 'Piece Flipping',
      value: 'Forbidden',
      detail: 'Proper rigid det(R)=+1 enforced',
    },
    {
      icon: Maximize,
      label: 'Dynamic Fabric Roll',
      value: summary ? `${summary.L} × ${summary.W} mm` : '6000 × 1500 mm',
      detail: 'Read dynamically from input JSON',
    },
  ];

  const finalsModules = [
    { icon: Compass, label: 'Grain-Line Angle Lock', tag: 'Finals Module' },
    { icon: Sparkles, label: 'Fabric Defect Zones', tag: 'Finals Module' },
    { icon: Grid, label: 'Plaid / Stripe Matching', tag: 'Finals Module' },
  ];

  return (
    <div className="space-y-2">
      <div className="grid grid-cols-2 gap-1.5">
        {activeModules.map((m) => {
          const Icon = m.icon;
          return (
            <div
              key={m.label}
              className="rounded-lg border p-2"
              style={{
                backgroundColor: 'var(--cad-panel-alt)',
                borderColor: 'var(--cad-border-subtle)',
              }}
            >
              <div className="flex items-center gap-1.5 text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
                <Icon className="w-3 h-3 text-emerald-400 shrink-0" />
                <span className="truncate">{m.label}</span>
              </div>
              <div className="font-mono-cad text-[11px] font-semibold mt-1 text-emerald-700 dark:text-emerald-400">
                {m.value}
              </div>
            </div>
          );
        })}
      </div>

      {/* Finals Extensibility Cards */}
      <div
        className="rounded-lg border border-dashed p-2 space-y-1.5"
        style={{ borderColor: 'var(--cad-border)' }}
      >
        <div className="flex items-center justify-between text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          <span>Finals Round Extensibility</span>
          <Lock className="w-3 h-3 opacity-65" />
        </div>
        <div className="space-y-1">
          {finalsModules.map((fm) => {
            const Icon = fm.icon;
            return (
              <div
                key={fm.label}
                className="flex items-center justify-between rounded px-2 py-1 text-[10.5px]"
                style={{ backgroundColor: 'var(--cad-panel-alt)' }}
              >
                <span className="flex items-center gap-1.5 opacity-80">
                  <Icon className="w-3 h-3 text-cyan-400" />
                  {fm.label}
                </span>
                <span className="font-mono-cad text-[9px] px-1.5 py-0.5 rounded bg-cyan-500/15 text-cyan-700 dark:text-cyan-400 font-semibold">
                  READY
                </span>
              </div>
            );
          })}
        </div>
      </div>
    </div>
  );
};
