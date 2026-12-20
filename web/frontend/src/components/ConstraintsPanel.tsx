import React from 'react';
import {
  Ban,
  CheckCircle2,
  Compass,
  Grid,
  Lock,
  Maximize,
  RotateCw,
  Scissors,
  Sparkles,
} from 'lucide-react';
import type { InputSummary, RotationMode } from '../types';

interface ConstraintsPanelProps {
  summary: InputSummary | null;
  rotationMode: RotationMode;
  isSolving: boolean;
  onRotationModeChange: (mode: RotationMode) => void;
}

export const ConstraintsPanel: React.FC<ConstraintsPanelProps> = ({
  summary,
  rotationMode,
  isSolving,
  onRotationModeChange,
}) => {
  const isOrtho = rotationMode === 'ortho90';

  const activeModules = [
    {
      icon: Scissors,
      label: 'Knife Kerf Clearance',
      value: '>= 1.000 mm',
      detail: 'Exact pairwise polygon & circle distance',
    },
    {
      icon: RotateCw,
      label: 'Rotation Policy',
      value: isOrtho ? '{0°,90°,180°,270°}' : '[0°, 360°) Free',
      detail: isOrtho ? 'BTC Web Demo & Grain-Safe mode' : 'Continuous arbitrary orientation',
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
    { icon: Compass, label: 'Grain-Line 90° / Ortho Lock', tag: isOrtho ? 'ACTIVE' : 'STANDBY', active: isOrtho },
    { icon: Sparkles, label: 'Fabric Defect Zones', tag: 'HOOK READY', active: false },
    { icon: Grid, label: 'Multi-Width / Plaid Match', tag: 'EXTENSIBLE', active: false },
  ];

  return (
    <div className="space-y-2.5">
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

      {/* Live Rotation Policy Switcher */}
      <div
        className="rounded-lg border p-2 space-y-1.5"
        style={{ backgroundColor: 'var(--cad-panel-alt)', borderColor: 'var(--cad-border-subtle)' }}
      >
        <div className="text-[10px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
          Quick Switch Rotation Mode
        </div>
        <div className="grid grid-cols-2 gap-1.5">
          <button
            type="button"
            disabled={isSolving}
            onClick={() => onRotationModeChange('free')}
            className={`rounded-md border px-2 py-1.5 text-left text-[10.5px] transition ${
              !isOrtho
                ? 'border-cyan-400 bg-cyan-500/15 text-cyan-700 dark:text-cyan-300 font-semibold'
                : 'opacity-75 hover:opacity-100'
            }`}
            style={{ borderColor: !isOrtho ? undefined : 'var(--cad-border)' }}
          >
            <div>360° Free (Spec)</div>
            <div className="text-[9.5px] opacity-75">Max density [0, 2π)</div>
          </button>
          <button
            type="button"
            disabled={isSolving}
            onClick={() => onRotationModeChange('ortho90')}
            className={`rounded-md border px-2 py-1.5 text-left text-[10.5px] transition ${
              isOrtho
                ? 'border-emerald-400 bg-emerald-500/15 text-emerald-700 dark:text-emerald-300 font-semibold'
                : 'opacity-75 hover:opacity-100'
            }`}
            style={{ borderColor: isOrtho ? undefined : 'var(--cad-border)' }}
          >
            <div>90° Ortho (BTC/Grain)</div>
            <div className="text-[9.5px] opacity-75">{'{0°,90°,180°,270°}'}</div>
          </button>
        </div>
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
                <span className="flex items-center gap-1.5 opacity-85">
                  {fm.active ? (
                    <CheckCircle2 className="w-3 h-3 text-emerald-400" />
                  ) : (
                    <Icon className="w-3 h-3 text-cyan-400" />
                  )}
                  {fm.label}
                </span>
                <span
                  className={`font-mono-cad text-[9px] px-1.5 py-0.5 rounded font-semibold ${
                    fm.active
                      ? 'bg-emerald-500/20 text-emerald-700 dark:text-emerald-400'
                      : 'bg-cyan-500/15 text-cyan-700 dark:text-cyan-400'
                  }`}
                >
                  {fm.tag}
                </span>
              </div>
            );
          })}
        </div>
      </div>
    </div>
  );
};
