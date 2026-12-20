import React, { useRef, useState } from 'react';
import {
  AlertOctagon,
  CheckCircle2,
  Crosshair,
  Download,
  FileJson,
  ShieldAlert,
  Upload,
} from 'lucide-react';
import type { CheckerError, CheckResult } from '../types';
import { errorPoint } from '../utils/cadMath';

interface VerifyPanelProps {
  checkResult: CheckResult | null;
  checkerEngine: string;
  activeErrorIndex: number | null;
  isVerifying: boolean;
  verifyErrorMsg: string | null;
  onVerifyFiles: (inputFile: File, outputFile: File) => void;
  onLoadBrokenDemo: () => void;
  onDownloadBrokenFixture: () => void;
  onJumpToError: (idx: number, err: CheckerError) => void;
}

export const VerifyPanel: React.FC<VerifyPanelProps> = ({
  checkResult,
  checkerEngine,
  activeErrorIndex,
  isVerifying,
  verifyErrorMsg,
  onVerifyFiles,
  onLoadBrokenDemo,
  onDownloadBrokenFixture,
  onJumpToError,
}) => {
  const [inputFile, setInputFile] = useState<File | null>(null);
  const [outputFile, setOutputFile] = useState<File | null>(null);
  const inRef = useRef<HTMLInputElement | null>(null);
  const outRef = useRef<HTMLInputElement | null>(null);

  const errors = checkResult?.errors ?? [];

  return (
    <div className="space-y-3">
      {/* Header Badge */}
      <div
        className="rounded-lg border p-2.5 text-xs"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div className="flex items-center justify-between">
          <span className="font-semibold">Independent Exact Verifier</span>
          <span className="font-mono-cad text-[10px] px-1.5 py-0.5 rounded bg-emerald-500/15 text-emerald-700 dark:text-emerald-400 font-semibold">
            {checkerEngine}
          </span>
        </div>
        <p className="text-[11px] mt-1 leading-relaxed" style={{ color: 'var(--cad-text-muted)' }}>
          Upload any <code className="font-mono-cad">(input.json, output.json)</code> pair to audit
          boundaries, rigid non-flipped congruence, set completeness, and exact 1.0 mm knife kerf.
        </p>
      </div>

      {/* Dual File Dropzones */}
      <div className="space-y-2">
        <div
          onClick={() => inRef.current?.click()}
          onDragOver={(e) => e.preventDefault()}
          onDrop={(e) => {
            e.preventDefault();
            const f = e.dataTransfer.files?.[0];
            if (f) setInputFile(f);
          }}
          className={`cursor-pointer rounded-lg border border-dashed p-2.5 bg-slate-50 dark:bg-[#131c2c] text-slate-900 dark:text-slate-100 hover:border-cyan-500 transition-colors ${
            inputFile ? 'border-cyan-500' : 'border-slate-300 dark:border-[#1e2d42]'
          }`}
        >
          <input
            ref={inRef}
            type="file"
            accept=".json,application/json"
            className="hidden"
            onChange={(e) => setInputFile(e.target.files?.[0] ?? null)}
          />
          <div className="flex items-center gap-2">
            <FileJson className="w-4 h-4 text-cyan-600 dark:text-cyan-400 shrink-0" />
            <div className="min-w-0 flex-1">
              <div className="text-[11px] font-semibold">1. Input Pattern JSON</div>
              <div className="font-mono-cad text-[10px] truncate text-slate-500 dark:text-slate-400">
                {inputFile ? inputFile.name : 'Click or drop input.json'}
              </div>
            </div>
            <Upload className="w-3.5 h-3.5 text-slate-500 dark:text-slate-400 shrink-0" />
          </div>
        </div>

        <div
          onClick={() => outRef.current?.click()}
          onDragOver={(e) => e.preventDefault()}
          onDrop={(e) => {
            e.preventDefault();
            const f = e.dataTransfer.files?.[0];
            if (f) setOutputFile(f);
          }}
          className={`cursor-pointer rounded-lg border border-dashed p-2.5 bg-slate-50 dark:bg-[#131c2c] text-slate-900 dark:text-slate-100 hover:border-amber-500 transition-colors ${
            outputFile ? 'border-amber-500' : 'border-slate-300 dark:border-[#1e2d42]'
          }`}
        >
          <input
            ref={outRef}
            type="file"
            accept=".json,application/json"
            className="hidden"
            onChange={(e) => setOutputFile(e.target.files?.[0] ?? null)}
          />
          <div className="flex items-center gap-2">
            <FileJson className="w-4 h-4 text-amber-600 dark:text-amber-400 shrink-0" />
            <div className="min-w-0 flex-1">
              <div className="text-[11px] font-semibold">2. Solution Output JSON</div>
              <div className="font-mono-cad text-[10px] truncate text-slate-500 dark:text-slate-400">
                {outputFile ? outputFile.name : 'Click or drop output.json'}
              </div>
            </div>
            <Upload className="w-3.5 h-3.5 text-slate-500 dark:text-slate-400 shrink-0" />
          </div>
        </div>

        <button
          type="button"
          disabled={!inputFile || !outputFile || isVerifying}
          onClick={() => {
            if (inputFile && outputFile) onVerifyFiles(inputFile, outputFile);
          }}
          className={`w-full flex items-center justify-center gap-2 rounded-lg px-3 py-2 text-xs font-semibold transition ${
            inputFile && outputFile && !isVerifying
              ? 'bg-cyan-500 text-slate-950 hover:bg-cyan-400 shadow-md shadow-cyan-500/20'
              : 'bg-slate-500/20 text-slate-600 dark:text-slate-400 cursor-not-allowed'
          }`}
        >
          <ShieldAlert className="w-4 h-4" />
          {isVerifying ? 'Auditing Geometry...' : 'Run Exact Verification'}
        </button>

        {/* Quick Judge Demo Buttons */}
        <div className="grid grid-cols-1 gap-1.5 pt-1">
          <button
            type="button"
            disabled={isVerifying}
            onClick={onLoadBrokenDemo}
            className="w-full flex items-center justify-center gap-1.5 rounded-lg border border-rose-500/50 bg-rose-500/15 px-2.5 py-1.5 text-[11px] font-semibold text-rose-700 dark:text-rose-400 hover:bg-rose-500/20 transition"
          >
            <AlertOctagon className="w-3.5 h-3.5" />
            Load Demo Error Case (Overlap / &lt;1mm / OOB)
          </button>
          <button
            type="button"
            onClick={onDownloadBrokenFixture}
            className="w-full flex items-center justify-center gap-1.5 rounded-lg border border-slate-300 dark:border-[#1e2d42] bg-white dark:bg-[#131c2c] text-slate-800 dark:text-slate-200 px-2.5 py-1.5 text-[10.5px] font-medium hover:border-cyan-500 transition-colors"
          >
            <Download className="w-3 h-3" />
            Download Flawed Fixture JSONs (for Upload Test)
          </button>
        </div>

        {verifyErrorMsg && (
          <div className="rounded-lg border border-rose-500/50 bg-rose-500/10 p-2 text-[11px] text-rose-700 dark:text-rose-400">
            {verifyErrorMsg}
          </div>
        )}
      </div>

      {/* Diagnostic Errors List */}
      {checkResult && (
        <div className="space-y-1.5">
          <div className="flex items-center justify-between text-[11px] font-semibold">
            <span>Audit Findings</span>
            {checkResult.valid ? (
              <span className="flex items-center gap-1 text-emerald-700 dark:text-emerald-400 font-mono-cad text-[10.5px]">
                <CheckCircle2 className="w-3.5 h-3.5" />0 Violations
              </span>
            ) : (
              <span className="font-mono-cad text-rose-700 dark:text-rose-400 text-[10.5px]">
                {errors.length} Violation{errors.length === 1 ? '' : 's'}
              </span>
            )}
          </div>

          {checkResult.valid ? (
            <div className="rounded-lg border border-emerald-500/40 bg-emerald-500/10 p-2.5 text-[11px] text-emerald-800 dark:text-emerald-300">
              All {checkResult.n} complete sets passed boundary, rigid non-flipped congruence (max err{' '}
              {checkResult.max_rigid_error_mm.toExponential(1)} mm), and exact ≥ 1.0 mm clearance checks.
            </div>
          ) : (
            <div className="space-y-1.5 max-h-72 overflow-y-auto pr-0.5">
              {errors.map((err, idx) => {
                const active = activeErrorIndex === idx;
                return (
                  <button
                    key={`${err.code}-${idx}`}
                    type="button"
                    onClick={() => onJumpToError(idx, err)}
                    className={`w-full text-left rounded-lg border p-2 transition ${
                      active
                        ? 'border-rose-500 bg-rose-500/20 ring-1 ring-rose-500/50'
                        : 'border-rose-500/40 bg-rose-500/10 hover:bg-rose-500/15'
                    }`}
                  >
                    <div className="flex items-center justify-between gap-1">
                      <span className="font-mono-cad text-[10px] font-bold px-1.5 py-0.5 rounded bg-rose-600 text-white">
                        #{idx + 1} {err.code}
                      </span>
                      {(() => {
                        const pt = errorPoint(err);
                        return pt ? (
                          <span className="flex items-center gap-1 font-mono-cad text-[10px] font-semibold text-rose-700 dark:text-rose-300">
                            <Crosshair className="w-3 h-3" />({pt[0].toFixed(1)}, {pt[1].toFixed(1)})
                          </span>
                        ) : (
                          <span className="font-mono-cad text-[10px] font-semibold px-1.5 py-0.5 rounded border border-rose-500/40 text-rose-700 dark:text-rose-300">
                            Sheet-level
                          </span>
                        );
                      })()}
                    </div>
                    <div className="text-[11px] mt-1 leading-snug text-slate-800 dark:text-slate-200">{err.message}</div>
                  </button>
                );
              })}
            </div>
          )}
        </div>
      )}
    </div>
  );
};
