import { useCallback, useEffect, useMemo, useRef, useState } from 'react';
import {
  Activity,
  ChevronDown,
  ChevronUp,
  Cpu,
  Download,
  Factory,
  FileCode2,
  FileJson,
  History,
  Layers,
  Moon,
  Play,
  RotateCw,
  Scale,
  Search,
  ShieldCheck,
  Sliders,
  Square,
  Sun,
  Terminal,
  Upload,
} from 'lucide-react';
import {
  downloadCustomSvg,
  fetchBrokenDemo,
  fetchSampleDetail,
  fetchSamples,
  fetchSystemInfo,
  inspectInputFile,
  streamSolverJob,
  triggerBlobDownload,
  verifyFiles,
  verifyPayloads,
} from './api';
import { CadViewport, type CadViewportHandle } from './components/CadViewport';
import { ComplianceModal } from './components/ComplianceModal';
import { ConstraintsPanel } from './components/ConstraintsPanel';
import { FactoryRoiPanel } from './components/FactoryRoiPanel';
import { KpiBanner } from './components/KpiBanner';
import { LiveTelemetryChart } from './components/LiveTelemetryChart';
import { PieceGallery } from './components/PieceGallery';
import { RunHistoryPanel } from './components/RunHistoryPanel';
import { VerifyPanel } from './components/VerifyPanel';
import type {
  CheckerError,
  CheckResult,
  ColorMode,
  CompleteEventData,
  GridSpacing,
  InputSummary,
  LayoutEventData,
  MarkerInput,
  Placement,
  ProgressEventData,
  RotationMode,
  RunHistoryItem,
  SampleMeta,
  SolverStrategy,
  SystemInfo,
  WorkspaceMode,
} from './types';
import { errorPoint, getSetColor } from './utils/cadMath';

const STRATEGIES: { id: SolverStrategy; name: string; desc: string }[] = [
  { id: 'auto', name: 'Auto', desc: 'Fast → Block → GLS' },
  { id: 'fast', name: 'Fast', desc: 'Instant Bottom-Left' },
  { id: 'block', name: 'Block Tiling', desc: 'Dipole + Interlock' },
  { id: 'gls', name: 'Deep GLS', desc: 'Multi-start Search' },
];

export default function App() {
  const viewportRef = useRef<CadViewportHandle | null>(null);
  const solveAbortRef = useRef<AbortController | null>(null);
  const latestPlacementsRef = useRef<Placement[]>([]);
  const activeRunCtxRef = useRef<{
    jobId: string;
    engine: string;
    startedAt: number;
    label: string;
    sampleId: string | null;
    strategy: SolverStrategy;
    rotationMode: RotationMode;
    timeLimit: number;
    threads: number;
    seed: number;
    inputData: MarkerInput;
    summary: InputSummary;
    progress: ProgressEventData[];
  } | null>(null);
  const inputFileRef = useRef<HTMLInputElement | null>(null);

  // Theme & workspace state
  const [isDark, setIsDark] = useState(true);
  const [mode, setMode] = useState<WorkspaceMode>('optimize');
  const [leftTab, setLeftTab] = useState<'controls' | 'gallery' | 'constraints'>('controls');
  const [bottomTab, setBottomTab] = useState<'telemetry' | 'history' | 'roi' | 'logs'>('telemetry');
  const [bottomExpanded, setBottomExpanded] = useState(true);
  const [complianceOpen, setComplianceOpen] = useState(false);

  // System & samples
  const [systemInfo, setSystemInfo] = useState<SystemInfo | null>(null);
  const [samples, setSamples] = useState<SampleMeta[]>([]);
  const [trainTotal, setTrainTotal] = useState(0);
  const [sampleSearch, setSampleSearch] = useState('');
  const [selectedSampleId, setSelectedSampleId] = useState<string>('');
  const [activeLabel, setActiveLabel] = useState<string>('01_real_garment_trouser.json');

  // Active input & solution state
  const [inputData, setInputData] = useState<MarkerInput | null>(null);
  const [summary, setSummary] = useState<InputSummary | null>(null);
  const [placements, setPlacements] = useState<Placement[]>([]);
  const [checkResult, setCheckResult] = useState<CheckResult | null>(null);

  // Solver parameters
  const [strategy, setStrategy] = useState<SolverStrategy>('auto');
  const [rotationMode, setRotationMode] = useState<RotationMode>('free');
  const [timeLimit, setTimeLimit] = useState<number>(8);
  const [threads, setThreads] = useState<number>(4);
  const [seed, setSeed] = useState<number>(42);

  // Live solving state
  const [activeJobId, setActiveJobId] = useState<string | null>(null);
  const [isSolving, setIsSolving] = useState(false);
  const [progressEvents, setProgressEvents] = useState<ProgressEventData[]>([]);
  const [liveN, setLiveN] = useState(0);
  const [liveUtil, setLiveUtil] = useState(0);
  const [liveWaste, setLiveWaste] = useState(0);
  const [liveStage, setLiveStage] = useState('');
  const [elapsedMs, setElapsedMs] = useState(0);
  const [solverError, setSolverError] = useState<string | null>(null);
  // BUG-06: input/upload problems are shown right under the dropzone, where the user just acted
  const [inputError, setInputError] = useState<string | null>(null);
  const [logs, setLogs] = useState<string[]>([]);

  // Viewport display options
  const [colorMode, setColorMode] = useState<ColorMode>('set');
  const [gridSpacing, setGridSpacing] = useState<GridSpacing>(100);
  const [showSafetyHalo, setShowSafetyHalo] = useState(false);
  const [isolatedSetId, setIsolatedSetId] = useState<number | null>(null);
  const [highlightedPieceId, setHighlightedPieceId] = useState<string | null>(null);
  const [activeErrorIndex, setActiveErrorIndex] = useState<number | null>(null);

  // Verify mode state
  const [isVerifying, setIsVerifying] = useState(false);
  const [verifyErrorMsg, setVerifyErrorMsg] = useState<string | null>(null);

  // History
  const [history, setHistory] = useState<RunHistoryItem[]>([]);

  const appendLog = useCallback((line: string) => {
    const ts = new Date().toLocaleTimeString('en-GB', { hour12: false });
    setLogs((prev) => [...prev.slice(-120), `[${ts}] ${line}`]);
  }, []);

  // Sync dark class on <html>
  useEffect(() => {
    const root = document.documentElement;
    if (isDark) root.classList.add('dark');
    else root.classList.remove('dark');
  }, [isDark]);

  // Initial load: system info + samples + auto-select first curated garment sample
  useEffect(() => {
    let mounted = true;
    (async () => {
      try {
        const [sys, smp] = await Promise.all([fetchSystemInfo(), fetchSamples('', 40)]);
        if (!mounted) return;
        setSystemInfo(sys);
        setThreads(Math.min(4, Math.max(1, sys.cpu_count)));
        setSamples(smp.samples);
        setTrainTotal(smp.train_total);
        appendLog(
          `Connected — Solver: ${sys.solver_engine} | Checker: ${sys.checker_engine} | ${sys.cpu_count} CPU threads`,
        );

        const defaultSample =
          smp.samples.find((s) => s.id.includes('01_real_garment')) ?? smp.samples[0];
        if (defaultSample) {
          setSelectedSampleId(defaultSample.id);
          const detail = await fetchSampleDetail(defaultSample.id);
          if (!mounted) return;
          setInputData(detail.input_data);
          setSummary(detail.summary);
          setActiveLabel(detail.filename);
          setLiveWaste(detail.summary.fabric_area);
          appendLog(
            `Loaded sample ${detail.filename} (${detail.summary.L}×${detail.summary.W} mm, ${detail.summary.total_pieces_per_set} pcs/set, n_max=${detail.summary.n_max})`,
          );
        }
      } catch (err) {
        if (mounted) {
          setSolverError(err instanceof Error ? err.message : 'Failed to connect to backend API.');
        }
      }
    })();
    return () => {
      mounted = false;
      solveAbortRef.current?.abort();
    };
  }, [appendLog]);

  // Search samples debounced (skip mount: the initial-load effect already fetched the list)
  const isInitialSearchRef = useRef(true);
  useEffect(() => {
    if (isInitialSearchRef.current) {
      isInitialSearchRef.current = false;
      return;
    }
    const t = setTimeout(async () => {
      try {
        const res = await fetchSamples(sampleSearch, 40);
        setSamples(res.samples);
        setTrainTotal(res.train_total);
      } catch {
        // ignore transient search error
      }
    }, 220);
    return () => clearTimeout(t);
  }, [sampleSearch]);

  // BUG-07: a new input while a job streams would mix the old job's layouts into the new input
  const cancelActiveSolve = useCallback(
    (reason: string) => {
      if (!solveAbortRef.current) return;
      solveAbortRef.current.abort();
      solveAbortRef.current = null;
      activeRunCtxRef.current = null;
      latestPlacementsRef.current = [];
      setIsSolving(false);
      appendLog(`Cancelled running job: ${reason}`);
    },
    [appendLog],
  );

  const handleSelectSample = useCallback(
    async (sampleId: string) => {
      if (!sampleId) return;
      cancelActiveSolve('sample changed');
      setSelectedSampleId(sampleId);
      setSolverError(null);
      setInputError(null);
      try {
        const detail = await fetchSampleDetail(sampleId);
        setInputData(detail.input_data);
        setSummary(detail.summary);
        setActiveLabel(detail.filename);
        setPlacements([]);
        setCheckResult(null);
        setProgressEvents([]);
        setLiveN(0);
        setLiveUtil(0);
        setLiveWaste(detail.summary.fabric_area);
        setElapsedMs(0);
        setIsolatedSetId(null);
        setHighlightedPieceId(null);
        setActiveErrorIndex(null);
        setActiveJobId(null);
        appendLog(
          `Loaded sample ${detail.filename} (${detail.summary.L}×${detail.summary.W} mm, n_max=${detail.summary.n_max})`,
        );
      } catch (err) {
        const msg = err instanceof Error ? err.message : 'Failed to load sample';
        setInputError(msg);
        appendLog(`ERROR: ${msg}`);
      }
    },
    [appendLog, cancelActiveSolve],
  );

  const handleUploadInputJson = useCallback(
    async (file: File) => {
      cancelActiveSolve('new input uploaded');
      setSolverError(null);
      setInputError(null);
      try {
        const res = await inspectInputFile(file);
        setSelectedSampleId('');
        setInputData(res.input_data);
        setSummary(res.summary);
        setActiveLabel(res.filename);
        setPlacements([]);
        setCheckResult(null);
        setProgressEvents([]);
        setLiveN(0);
        setLiveUtil(0);
        setLiveWaste(res.summary.fabric_area);
        setElapsedMs(0);
        setIsolatedSetId(null);
        setHighlightedPieceId(null);
        setActiveErrorIndex(null);
        setActiveJobId(null);
        appendLog(
          `Uploaded custom pattern ${res.filename} (${res.summary.L}×${res.summary.W} mm, ${res.summary.total_pieces_per_set} pcs/set)`,
        );
      } catch (err) {
        const msg = `${file.name}: ${err instanceof Error ? err.message : 'Invalid input JSON'}`;
        setInputError(msg);
        appendLog(`ERROR: ${msg}`);
      }
    },
    [appendLog, cancelActiveSolve],
  );

  const handleRunSolver = useCallback(async () => {
    if (!inputData || !summary || isSolving) return;
    solveAbortRef.current?.abort();
    const controller = new AbortController();
    solveAbortRef.current = controller;
    latestPlacementsRef.current = [];

    setSolverError(null);
    setIsSolving(true);
    setCheckResult(null);
    setPlacements([]);
    setProgressEvents([]);
    setLiveN(0);
    setLiveUtil(0);
    setLiveWaste(summary.fabric_area);
    setLiveStage('init');
    setElapsedMs(0);
    setIsolatedSetId(null);
    setActiveErrorIndex(null);
    setMode('optimize');

    const snapshotInput = inputData;
    const snapshotSummary = summary;
    const snapshotLabel = activeLabel;
    const snapshotSampleId = selectedSampleId || null;
    const snapshotStrategy = strategy;
    const snapshotRotationMode = rotationMode;
    const snapshotTimeLimit = timeLimit;
    const snapshotThreads = threads;
    const snapshotSeed = seed;

    const collectedProgress: ProgressEventData[] = [];
    const runCtx = {
      jobId: `run_${Date.now().toString(36)}`,
      engine: systemInfo?.solver_engine ?? 'C++20 Native',
      startedAt: performance.now(),
      label: snapshotLabel,
      sampleId: snapshotSampleId,
      strategy: snapshotStrategy,
      rotationMode: snapshotRotationMode,
      timeLimit: snapshotTimeLimit,
      threads: snapshotThreads,
      seed: snapshotSeed,
      inputData: snapshotInput,
      summary: snapshotSummary,
      progress: collectedProgress,
    };
    activeRunCtxRef.current = runCtx;

    let completed = false;

    try {
      await streamSolverJob(
        {
          sample_id: snapshotSampleId,
          input_data: snapshotInput,
          label: snapshotLabel,
          time_limit: snapshotTimeLimit,
          threads: snapshotThreads,
          strategy: snapshotStrategy,
          rotation_mode: snapshotRotationMode,
          seed: snapshotSeed,
        },
        {
          onMeta: (meta) => {
            if (controller.signal.aborted) return; // stale job (BUG-07)
            runCtx.jobId = meta.job_id;
            runCtx.engine = meta.engine;
            setActiveJobId(meta.job_id);
            appendLog(
              `Started Job #${meta.job_id} [${meta.engine}] strategy=${snapshotStrategy}, rot=${snapshotRotationMode}, limit=${snapshotTimeLimit}s, threads=${meta.threads}, seed=${snapshotSeed}`,
            );
          },
          onProgress: (data) => {
            if (controller.signal.aborted) return; // stale job (BUG-07)
            collectedProgress.push(data);
            setProgressEvents((prev) => [...prev, data]);
            setLiveN(data.n);
            setLiveUtil(data.utilization);
            setLiveWaste(data.waste_area);
            setLiveStage(data.stage);
            setElapsedMs(data.ts_ms);
          },
          onLayout: (data: LayoutEventData) => {
            if (controller.signal.aborted) return; // stale job (BUG-07)
            latestPlacementsRef.current = data.placements;
            setPlacements(data.placements);
            setLiveN(data.n);
            setLiveUtil(data.utilization);
            setLiveWaste(data.waste_area);
            setElapsedMs(data.ts_ms);
          },
          onComplete: (data: CompleteEventData) => {
            if (controller.signal.aborted) return; // stale job (BUG-07)
            completed = true;
            solveAbortRef.current = null;
            activeRunCtxRef.current = null;
            const finalPlacements = data.placements ?? latestPlacementsRef.current;
            latestPlacementsRef.current = finalPlacements;
            setIsSolving(false);
            setActiveJobId(data.job_id);
            setPlacements(finalPlacements);
            setCheckResult(data.check_result);
            setElapsedMs(data.elapsed_ms);
            if (data.check_result) {
              setLiveN(data.check_result.n);
              setLiveUtil(data.check_result.utilization);
              setLiveWaste(data.check_result.waste_area);
            }
            if (data.error_message) {
              setSolverError(data.error_message);
            }
            const chk = data.check_result;
            appendLog(
              `Job #${data.job_id} ${data.status.toUpperCase()} in ${data.elapsed_ms}ms — ` +
                `${chk?.valid ? 'VALID' : 'INVALID'}, n=${chk?.n ?? 0}, util=${((chk?.utilization ?? 0) * 100).toFixed(2)}%, ` +
                `min_gap=${chk?.min_clearance_mm != null ? chk.min_clearance_mm.toFixed(4) + 'mm' : 'N/A'}`,
            );

            const item: RunHistoryItem = {
              id: data.job_id,
              timestamp: new Date().toLocaleTimeString('en-GB', { hour12: false }),
              label: snapshotLabel,
              sampleId: snapshotSampleId,
              strategy: snapshotStrategy,
              rotationMode: snapshotRotationMode,
              timeLimit: snapshotTimeLimit,
              threads: snapshotThreads,
              seed: snapshotSeed,
              engine: data.engine,
              status: data.status,
              elapsedMs: data.elapsed_ms,
              inputData: snapshotInput,
              summary: snapshotSummary,
              placements: finalPlacements,
              checkResult: data.check_result,
              progress: [...collectedProgress],
            };
            setHistory((prev) => [item, ...prev].slice(0, 30));
          },
          onError: (msg) => {
            if (controller.signal.aborted) return; // stale job (BUG-07)
            completed = true;
            setSolverError(msg);
            appendLog(`ERROR: ${msg}`);
          },
        },
        controller.signal,
      );

      if (!completed && !controller.signal.aborted) {
        setIsSolving(false);
        solveAbortRef.current = null;
        activeRunCtxRef.current = null;
      }
    } catch (err) {
      if (controller.signal.aborted) {
        return;
      }
      setIsSolving(false);
      solveAbortRef.current = null;
      activeRunCtxRef.current = null;
      const msg = err instanceof Error ? err.message : 'Failed to run solver stream';
      setSolverError(msg);
      appendLog(`ERROR: ${msg}`);
    }
  }, [
    activeLabel,
    appendLog,
    inputData,
    isSolving,
    rotationMode,
    seed,
    selectedSampleId,
    strategy,
    summary,
    systemInfo?.solver_engine,
    threads,
    timeLimit,
  ]);

  const handleStopSolver = useCallback(async () => {
    if (!isSolving) return;
    const ctx = activeRunCtxRef.current;
    appendLog(`Stopping Job #${ctx?.jobId ?? activeJobId ?? 'active'} (preserving & verifying best layout)...`);
    solveAbortRef.current?.abort();
    solveAbortRef.current = null;
    activeRunCtxRef.current = null;

    const bestPlacements = latestPlacementsRef.current;
    const stopElapsed = ctx ? Math.max(1, Math.round(performance.now() - ctx.startedAt)) : elapsedMs;

    if (ctx && bestPlacements.length > 0) {
      try {
        const verified = await verifyPayloads(ctx.inputData, { placements: bestPlacements }, ctx.rotationMode);
        setPlacements(bestPlacements);
        setCheckResult(verified.check_result);
        setElapsedMs(stopElapsed);
        setLiveN(verified.check_result.n);
        setLiveUtil(verified.check_result.utilization);
        setLiveWaste(verified.check_result.waste_area);
        appendLog(
          `Job #${ctx.jobId} STOPPED in ${stopElapsed}ms — ` +
            `${verified.check_result.valid ? 'VALID' : 'INVALID'}, n=${verified.check_result.n}, ` +
            `util=${(verified.check_result.utilization * 100).toFixed(2)}%`,
        );
        const item: RunHistoryItem = {
          id: ctx.jobId,
          timestamp: new Date().toLocaleTimeString('en-GB', { hour12: false }),
          label: ctx.label,
          sampleId: ctx.sampleId,
          strategy: ctx.strategy,
          rotationMode: ctx.rotationMode,
          timeLimit: ctx.timeLimit,
          threads: ctx.threads,
          seed: ctx.seed,
          engine: ctx.engine,
          status: 'stopped',
          elapsedMs: stopElapsed,
          inputData: ctx.inputData,
          summary: ctx.summary,
          placements: bestPlacements,
          checkResult: verified.check_result,
          progress: [...ctx.progress],
        };
        setHistory((prev) => [item, ...prev].slice(0, 30));
      } catch (err) {
        setSolverError(err instanceof Error ? err.message : 'Failed to verify stopped layout');
      } finally {
        setIsSolving(false);
      }
    } else {
      setIsSolving(false);
      appendLog(`Job #${ctx?.jobId ?? activeJobId ?? 'active'} STOPPED before first layout.`);
    }
  }, [activeJobId, appendLog, elapsedMs, isSolving]);

  const handleVerifyFiles = useCallback(
    async (inFile: File, outFile: File) => {
      setIsVerifying(true);
      setVerifyErrorMsg(null);
      setActiveErrorIndex(null);
      try {
        const t0 = performance.now();
        const res = await verifyFiles(inFile, outFile, rotationMode);
        const verifyMs = Math.max(1, Math.round(performance.now() - t0));
        cancelActiveSolve('switched to verification');
        setSelectedSampleId('');
        setProgressEvents([]);
        setInputData(res.input_data);
        setSummary(res.summary);
        setPlacements(res.output_data.placements);
        setCheckResult(res.check_result);
        setActiveLabel(`${inFile.name} + ${outFile.name}`);
        setActiveJobId(null);
        setIsolatedSetId(null);
        setHighlightedPieceId(null);
        setElapsedMs(verifyMs);
        setLiveN(res.check_result.n);
        setLiveUtil(res.check_result.utilization);
        setLiveWaste(res.check_result.waste_area);
        appendLog(
          `Verified ${outFile.name}: ${res.check_result.valid ? 'VALID' : `INVALID (${res.check_result.errors.length} errors)`}, n=${res.check_result.n}`,
        );
        setTimeout(() => viewportRef.current?.fitToScreen(), 60);
      } catch (err) {
        setCheckResult(null); // do not leave the previous audit under the new error banner
        setVerifyErrorMsg(err instanceof Error ? err.message : 'Verification failed');
      } finally {
        setIsVerifying(false);
      }
    },
    [appendLog, cancelActiveSolve, rotationMode],
  );

  const handleLoadBrokenDemo = useCallback(async () => {
    setIsVerifying(true);
    setVerifyErrorMsg(null);
    setActiveErrorIndex(null);
    try {
      const t0 = performance.now();
      const res = await fetchBrokenDemo();
      const verifyMs = Math.max(1, Math.round(performance.now() - t0));
      cancelActiveSolve('switched to verification');
      setSelectedSampleId('');
      setProgressEvents([]);
      setInputData(res.input_data);
      setSummary(res.summary);
      setPlacements(res.output_data.placements);
      setCheckResult(res.check_result);
      setActiveLabel('Verify Demo (3 Intentional Violations)');
      setActiveJobId(null);
      setIsolatedSetId(null);
      setHighlightedPieceId(null);
      setElapsedMs(verifyMs);
      setLiveN(res.check_result.n);
      setLiveUtil(res.check_result.utilization);
      setLiveWaste(res.check_result.waste_area);
      appendLog(
        `Loaded flawed demo: INVALID (${res.check_result.errors.length} violations detected: ${res.check_result.errors.map((e) => e.code).join(', ')})`,
      );
      setTimeout(() => viewportRef.current?.fitToScreen(), 60);
    } catch (err) {
      setCheckResult(null);
      setVerifyErrorMsg(err instanceof Error ? err.message : 'Failed to load demo');
    } finally {
      setIsVerifying(false);
    }
  }, [appendLog, cancelActiveSolve]);

  const handleDownloadBrokenFixture = useCallback(async () => {
    try {
      const res = await fetchBrokenDemo();
      const inBlob = new Blob([JSON.stringify(res.input_data, null, 2)], {
        type: 'application/json',
      });
      const outBlob = new Blob([JSON.stringify(res.output_data, null, 2)], {
        type: 'application/json',
      });
      triggerBlobDownload(inBlob, 'demo_verify_input.json');
      setTimeout(() => triggerBlobDownload(outBlob, 'demo_verify_broken_output.json'), 250);
    } catch (err) {
      setVerifyErrorMsg(err instanceof Error ? err.message : 'Download failed');
    }
  }, []);

  const handleJumpToError = useCallback((idx: number, err: CheckerError) => {
    setActiveErrorIndex(idx);
    const pt = errorPoint(err);
    if (!pt) {
      viewportRef.current?.fitToScreen(); // sheet-level error has no point to zoom to
      return;
    }
    const targetScale = err.code === 'CLEARANCE_VIOLATION' ? 18 : 2.2;
    viewportRef.current?.zoomToPoint(pt[0], pt[1], targetScale);
  }, []);

  const handleExportJson = useCallback(() => {
    if (!inputData || !checkResult) return;
    // Competition-strict JSON output format (stateless client-side export)
    const clean = placements.map((pl) =>
      pl.center
        ? { set_id: pl.set_id, piece_id: pl.piece_id, center: pl.center }
        : { set_id: pl.set_id, piece_id: pl.piece_id, vertices: pl.vertices },
    );
    const jsonStr =
      clean.length <= 200
        ? JSON.stringify({ placements: clean }, null, 2)
        : JSON.stringify({ placements: clean });
    const blob = new Blob([jsonStr], {
      type: 'application/json',
    });
    const suffix = activeJobId ? `_${activeJobId}` : '';
    triggerBlobDownload(blob, `markerflow${suffix}_n${checkResult?.n ?? liveN}.json`);
  }, [activeJobId, checkResult, inputData, liveN, placements]);

  const handleExportSvg = useCallback(async () => {
    if (!inputData || !checkResult) return;
    try {
      const suffix = activeJobId ? `_${activeJobId}` : '';
      await downloadCustomSvg(
        inputData,
        { placements },
        checkResult,
        `markerflow${suffix}_n${checkResult?.n ?? liveN}.svg`,
      );
    } catch (err) {
      setSolverError(err instanceof Error ? err.message : 'SVG export failed');
    }
  }, [activeJobId, checkResult, inputData, liveN, placements]);

  const handleSelectHistoryRun = useCallback((run: RunHistoryItem) => {
    setActiveJobId(run.id);
    setActiveLabel(run.label);
    setInputData(run.inputData);
    setSummary(run.summary);
    setPlacements(run.placements);
    setCheckResult(run.checkResult);
    setProgressEvents(run.progress);
    setElapsedMs(run.elapsedMs);
    setLiveN(run.checkResult?.n ?? 0);
    setLiveUtil(run.checkResult?.utilization ?? 0);
    setLiveWaste(run.checkResult?.waste_area ?? run.summary.fabric_area);
    setIsolatedSetId(null);
    setHighlightedPieceId(null);
    setActiveErrorIndex(null);
    setMode('optimize');
    setTimeout(() => viewportRef.current?.fitToScreen(), 50);
  }, []);

  // Group samples cleanly for dropdown
  const groupedSamples = useMemo(() => {
    const groups = new Map<string, SampleMeta[]>();
    for (const s of samples) {
      const list = groups.get(s.group) ?? [];
      list.push(s);
      groups.set(s.group, list);
    }
    return Array.from(groups.entries());
  }, [samples]);

  // Unique set_ids currently placed on canvas
  const placedSetIds = useMemo(() => {
    const s = new Set<number>();
    for (const pl of placements) s.add(pl.set_id);
    return Array.from(s).sort((a, b) => a - b);
  }, [placements]);

  // BUG-10: {"placements": []} (n = 0) is a valid, exportable answer
  const canExport = Boolean(inputData && checkResult && !isSolving);

  return (
    <div className="flex flex-col h-screen w-screen overflow-hidden bg-slate-100 dark:bg-[#080c14] text-slate-900 dark:text-slate-100">
      {/* 1. Top Precision Studio Header */}
      <header className="flex items-center justify-between gap-3 px-3.5 h-12 border-b shrink-0 bg-white dark:bg-[#0e1522] border-slate-300 dark:border-[#1e2d42]">
        {/* Brand Identity */}
        <div className="flex items-center gap-2.5 min-w-0 flex-1 overflow-hidden">
          <div className="flex items-center justify-center w-8 h-8 rounded-lg bg-gradient-to-br from-cyan-500 to-blue-600 text-white shadow-sm shrink-0">
            <svg viewBox="0 0 24 24" className="w-5 h-5" fill="none" stroke="currentColor" strokeWidth="2.1">
              <path d="M3 19V5h18v14H3Z" strokeOpacity="0.4" />
              <path d="M6 16l4-8 4 5 4-6" strokeLinecap="round" strokeLinejoin="round" />
              <circle cx="18" cy="14" r="2.2" />
            </svg>
          </div>
          <div className="min-w-0">
            <div className="flex items-center gap-2">
              <h1 className="text-sm font-bold tracking-tight truncate">MarkerFlow Studio</h1>
              <span className="hidden lg:inline-block shrink-0 whitespace-nowrap font-mono-cad text-[10px] px-1.5 py-0.5 rounded bg-cyan-500/15 text-cyan-700 dark:text-cyan-400 font-semibold">
                {systemInfo === null ? 'CONNECTING…' : systemInfo.deployment_mode === 'vercel' ? 'CLOUD CAD' : 'OFFLINE CAD'}
              </span>
            </div>
            <p className="hidden xl:block text-[10.5px] leading-none mt-0.5 truncate" style={{ color: 'var(--cad-text-muted)' }}>
              2D Irregular Marker Optimization · Exact 1.0 mm Kerf Audit
            </p>
          </div>
        </div>

        {/* Mode Switcher */}
        <div className="flex items-center rounded-lg border border-slate-300 dark:border-[#1e2d42] bg-slate-100 dark:bg-[#131c2c] p-0.5 text-xs font-medium shrink-0">
          <button
            type="button"
            onClick={() => setMode('optimize')}
            className={`flex items-center gap-1.5 rounded-md px-3 py-1 transition-colors ${
              mode === 'optimize'
                ? 'bg-cyan-500 text-slate-950 font-semibold shadow-sm'
                : 'text-slate-700 dark:text-slate-300 hover:text-slate-950 dark:hover:text-white'
            }`}
          >
            <Activity className="w-3.5 h-3.5" />
            Optimize &amp; Nest
          </button>
          <button
            type="button"
            onClick={() => setMode('verify')}
            className={`flex items-center gap-1.5 rounded-md px-3 py-1 transition-colors ${
              mode === 'verify'
                ? 'bg-cyan-500 text-slate-950 font-semibold shadow-sm'
                : 'text-slate-700 dark:text-slate-300 hover:text-slate-950 dark:hover:text-white'
            }`}
          >
            <ShieldCheck className="w-3.5 h-3.5" />
            Verify &amp; Audit
          </button>
        </div>

        {/* Right Status Badges + Exports + Theme */}
        <div className="flex items-center gap-2 shrink-0">
          {systemInfo && (
            <div
              className={`hidden lg:flex items-center gap-1.5 rounded-md border px-2 py-1 text-[11px] font-mono-cad font-semibold ${
                systemInfo.solver_is_native
                  ? 'border-emerald-500/50 bg-emerald-500/15 text-emerald-700 dark:text-emerald-400'
                  : 'border-amber-500/50 bg-amber-500/15 text-amber-700 dark:text-amber-400'
              }`}
              title={
                systemInfo.solver_is_native
                  ? `Using native binary: ${systemInfo.solver_path}`
                  : 'Native C++20 binary (build/solver) not found — automatically running Built-in Python Demo Solver via Zero-Friction Adapter'
              }
            >
              <Cpu className="w-3.5 h-3.5" />
              Engine: {systemInfo.solver_engine}
            </div>
          )}

          <button
            type="button"
            onClick={() => setComplianceOpen(true)}
            className="hidden xl:flex items-center gap-1 rounded-md border border-violet-500/40 bg-violet-500/10 px-2 py-1 text-[10.5px] font-semibold text-violet-700 dark:text-violet-300 hover:bg-violet-500/20 transition"
            title="Responsible AI, Zero-PII Offline Security & Third-Party License Disclosure (Điều 10–11)"
          >
            <Scale className="w-3.5 h-3.5" />
            AI &amp; Privacy
          </button>

          <button
            type="button"
            disabled={!canExport}
            onClick={handleExportJson}
            className={`flex items-center gap-1 rounded-md border px-2.5 py-1 text-xs font-medium transition ${
              canExport
                ? 'border-cyan-500/50 bg-cyan-500/10 text-cyan-700 dark:text-cyan-400 hover:bg-cyan-500/20'
                : 'opacity-40 cursor-not-allowed'
            }`}
            style={{ borderColor: canExport ? undefined : 'var(--cad-border)' }}
            title="Download competition-spec Output JSON"
          >
            <FileJson className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">Export JSON</span>
          </button>

          <button
            type="button"
            disabled={!canExport}
            onClick={handleExportSvg}
            className={`flex items-center gap-1 rounded-md border px-2.5 py-1 text-xs font-medium transition ${
              canExport
                ? 'border-emerald-500/50 bg-emerald-500/10 text-emerald-700 dark:text-emerald-400 hover:bg-emerald-500/20'
                : 'opacity-40 cursor-not-allowed'
            }`}
            style={{ borderColor: canExport ? undefined : 'var(--cad-border)' }}
            title="Download high-precision CAD SVG"
          >
            <Download className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">Export SVG</span>
          </button>

          <button
            type="button"
            onClick={() => setIsDark((v) => !v)}
            className="rounded-md border p-1.5 opacity-80 hover:opacity-100 transition"
            style={{ borderColor: 'var(--cad-border)' }}
            title={isDark ? 'Switch to Light Blueprint Drafting Mode' : 'Switch to Precision Dark Mode'}
          >
            {isDark ? <Sun className="w-4 h-4 text-amber-400" /> : <Moon className="w-4 h-4 text-slate-700" />}
          </button>
        </div>
      </header>

      {/* 2. KPI & Verification Banner */}
      <KpiBanner
        summary={summary}
        checkResult={checkResult}
        liveN={liveN}
        liveUtilization={liveUtil}
        liveWasteArea={liveWaste}
        liveStage={liveStage}
        elapsedMs={elapsedMs}
        isSolving={isSolving}
        onZoomTightestGap={() => viewportRef.current?.zoomToTightestGap()}
      />

      {/* 3. Main Split Workspace (Left Dock + Right CAD Viewport & Bottom Drawer) */}
      <div className="flex flex-1 min-h-0 overflow-hidden">
        {/* Left Control Dock */}
        <aside className="w-[272px] lg:w-[310px] xl:w-[345px] border-r flex flex-col shrink-0 overflow-hidden bg-white dark:bg-[#0e1522] border-slate-300 dark:border-[#1e2d42] text-slate-900 dark:text-slate-100">
          {mode === 'optimize' ? (
            <>
              {/* Dock Sub-Tabs */}
              <div
                className="grid grid-cols-3 border-b text-[11px] font-semibold shrink-0"
                style={{ borderColor: 'var(--cad-border)' }}
              >
                <button
                  type="button"
                  onClick={() => setLeftTab('controls')}
                  className={`flex items-center justify-center gap-1 py-2 border-b-2 transition ${
                    leftTab === 'controls'
                      ? 'border-cyan-500 text-cyan-700 dark:text-cyan-400'
                      : 'border-transparent opacity-70 hover:opacity-100'
                  }`}
                >
                  <Sliders className="w-3.5 h-3.5" />
                  Solver
                </button>
                <button
                  type="button"
                  onClick={() => setLeftTab('gallery')}
                  className={`flex items-center justify-center gap-1 py-2 border-b-2 transition ${
                    leftTab === 'gallery'
                      ? 'border-cyan-500 text-cyan-700 dark:text-cyan-400'
                      : 'border-transparent opacity-70 hover:opacity-100'
                  }`}
                >
                  <Layers className="w-3.5 h-3.5" />
                  Pieces ({summary?.piece_types ?? 0})
                </button>
                <button
                  type="button"
                  onClick={() => setLeftTab('constraints')}
                  className={`flex items-center justify-center gap-1 py-2 border-b-2 transition ${
                    leftTab === 'constraints'
                      ? 'border-cyan-500 text-cyan-700 dark:text-cyan-400'
                      : 'border-transparent opacity-70 hover:opacity-100'
                  }`}
                >
                  <FileCode2 className="w-3.5 h-3.5" />
                  Rules
                </button>
              </div>

              <div className="flex-1 overflow-y-auto p-3 space-y-3.5">
                {leftTab === 'controls' && (
                  <>
                    {/* Input Pattern Selector + Drag & Drop */}
                    <section className="space-y-2">
                      <div className="flex items-center justify-between text-[11px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
                        <span>Input Pattern Dataset</span>
                        {trainTotal > 0 && (
                          <span className="font-mono-cad text-[10px] opacity-80">
                            +{trainTotal} train
                          </span>
                        )}
                      </div>

                      {/* Filter search */}
                      <div className="relative">
                        <Search
                          className="w-3.5 h-3.5 absolute left-2.5 top-1/2 -translate-y-1/2 opacity-55"
                        />
                        <input
                          type="text"
                          value={sampleSearch}
                          onChange={(e) => setSampleSearch(e.target.value)}
                          placeholder="Search curated or train/set_000..."
                          className="w-full rounded-lg border pl-8 pr-2.5 py-1.5 text-xs outline-none focus:border-cyan-400 transition"
                          style={{
                            backgroundColor: 'var(--cad-panel-alt)',
                            borderColor: 'var(--cad-border)',
                          }}
                        />
                      </div>

                      {/* Grouped Select */}
                      <select
                        value={selectedSampleId}
                        onChange={(e) => handleSelectSample(e.target.value)}
                        className="w-full rounded-lg border px-2.5 py-1.5 text-xs font-medium outline-none focus:border-cyan-400"
                        style={{
                          backgroundColor: 'var(--cad-panel-alt)',
                          borderColor: 'var(--cad-border)',
                        }}
                      >
                        {!selectedSampleId && <option value="">Custom Uploaded File ({activeLabel})</option>}
                        {groupedSamples.map(([grp, list]) => (
                          <optgroup key={grp} label={grp}>
                            {list.map((s) => (
                              <option key={s.id} value={s.id}>
                                {s.filename} ({s.L}×{s.W}, {s.total_pieces_per_set}p, n≤{s.n_max}
                                {s.has_circles ? ', ●' : ''})
                              </option>
                            ))}
                          </optgroup>
                        ))}
                      </select>

                      {/* Drag & Drop Input Upload */}
                      <div
                        onClick={() => inputFileRef.current?.click()}
                        onDragOver={(e) => e.preventDefault()}
                        onDrop={(e) => {
                          e.preventDefault();
                          const f = e.dataTransfer.files?.[0];
                          if (f) handleUploadInputJson(f);
                        }}
                        className="cursor-pointer rounded-lg border border-dashed px-3 py-2 text-center hover:border-cyan-400 transition"
                        style={{
                          backgroundColor: 'var(--cad-panel-alt)',
                          borderColor: 'var(--cad-border)',
                        }}
                      >
                        <input
                          ref={inputFileRef}
                          type="file"
                          accept=".json,application/json"
                          className="hidden"
                          onChange={(e) => {
                            const f = e.target.files?.[0];
                            if (f) handleUploadInputJson(f);
                            e.target.value = '';
                          }}
                        />
                        <div className="flex items-center justify-center gap-1.5 text-[11px] font-medium">
                          <Upload className="w-3.5 h-3.5 text-cyan-400" />
                          <span>Drop Input JSON or click to browse</span>
                        </div>
                      </div>
                      {inputError && (
                        <div
                          role="alert"
                          className="rounded-lg border border-rose-500/50 bg-rose-500/15 p-2 text-[11px] text-rose-700 dark:text-rose-400 break-words"
                        >
                          {inputError}
                        </div>
                      )}
                    </section>

                    {/* Solver Strategy & Hyperparameters */}
                    <section className="space-y-2.5 pt-2 border-t" style={{ borderColor: 'var(--cad-border-subtle)' }}>
                      <div className="text-[11px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
                        Optimization Strategy
                      </div>
                      <div className="grid grid-cols-2 gap-1.5">
                        {STRATEGIES.map((st) => {
                          const active = strategy === st.id;
                          return (
                            <button
                              key={st.id}
                              type="button"
                              disabled={isSolving}
                              onClick={() => setStrategy(st.id)}
                              className={`text-left rounded-lg border px-2.5 py-1.5 transition ${
                                active
                                  ? 'border-cyan-400 bg-cyan-500/15 ring-1 ring-cyan-400/35'
                                  : 'hover:border-cyan-500/40'
                              }`}
                              style={{
                                backgroundColor: active ? undefined : 'var(--cad-panel-alt)',
                                borderColor: active ? undefined : 'var(--cad-border-subtle)',
                              }}
                            >
                              <div className={`text-xs font-semibold ${active ? 'text-cyan-400' : ''}`}>
                                {st.name}
                              </div>
                              <div className="text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
                                {st.desc}
                              </div>
                            </button>
                          );
                        })}
                      </div>

                      {/* Dual Rotation Policy Switcher */}
                      <div className="space-y-1.5 pt-1">
                        <div className="flex items-center justify-between text-[11px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
                          <span className="flex items-center gap-1">
                            <RotateCw className="w-3 h-3 text-cyan-400" />
                            Rotation Mode
                          </span>
                          <span className="font-mono-cad text-[9.5px] text-emerald-500">
                            {rotationMode === 'ortho90' ? 'BTC WEB / GRAIN' : 'SPEC [0, 360°)'}
                          </span>
                        </div>
                        <div className="grid grid-cols-2 gap-1.5">
                          <button
                            type="button"
                            disabled={isSolving}
                            onClick={() => setRotationMode('free')}
                            className={`text-left rounded-lg border px-2.5 py-1.5 transition ${
                              rotationMode === 'free'
                                ? 'border-cyan-400 bg-cyan-500/15 ring-1 ring-cyan-400/35'
                                : 'hover:border-cyan-500/40'
                            }`}
                            style={{
                              backgroundColor: rotationMode === 'free' ? undefined : 'var(--cad-panel-alt)',
                              borderColor: rotationMode === 'free' ? undefined : 'var(--cad-border-subtle)',
                            }}
                          >
                            <div className={`text-xs font-semibold ${rotationMode === 'free' ? 'text-cyan-400' : ''}`}>
                              360° Free
                            </div>
                            <div className="text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
                              Continuous Spec
                            </div>
                          </button>
                          <button
                            type="button"
                            disabled={isSolving}
                            onClick={() => setRotationMode('ortho90')}
                            className={`text-left rounded-lg border px-2.5 py-1.5 transition ${
                              rotationMode === 'ortho90'
                                ? 'border-emerald-400 bg-emerald-500/15 ring-1 ring-emerald-400/35'
                                : 'hover:border-emerald-500/40'
                            }`}
                            style={{
                              backgroundColor: rotationMode === 'ortho90' ? undefined : 'var(--cad-panel-alt)',
                              borderColor: rotationMode === 'ortho90' ? undefined : 'var(--cad-border-subtle)',
                            }}
                          >
                            <div className={`text-xs font-semibold ${rotationMode === 'ortho90' ? 'text-emerald-400' : ''}`}>
                              90° Ortho
                            </div>
                            <div className="text-[10px]" style={{ color: 'var(--cad-text-muted)' }}>
                              BTC Demo / Grain
                            </div>
                          </button>
                        </div>
                      </div>

                      {/* Time Limit Slider */}
                      <div className="space-y-1">
                        <div className="flex items-center justify-between text-[11px]">
                          <span style={{ color: 'var(--cad-text-muted)' }}>Time Limit</span>
                          <span className="font-mono-cad font-semibold text-cyan-400">{timeLimit} s</span>
                        </div>
                        <input
                          type="range"
                          min={5}
                          max={115}
                          step={1}
                          value={timeLimit}
                          disabled={isSolving}
                          onChange={(e) => setTimeLimit(Number(e.target.value))}
                          className="cad-slider w-full"
                        />
                        <div className="flex justify-between font-mono-cad text-[9.5px] opacity-55">
                          <span>5s</span>
                          <span>30s</span>
                          <span>60s</span>
                          <span>115s</span>
                        </div>
                      </div>

                      {/* Threads & Seed */}
                      <div className="grid grid-cols-2 gap-2">
                        <div>
                          <label className="block text-[10.5px] mb-1" style={{ color: 'var(--cad-text-muted)' }}>
                            CPU Threads
                          </label>
                          <select
                            value={threads}
                            disabled={isSolving}
                            onChange={(e) => setThreads(Number(e.target.value))}
                            className="w-full rounded-lg border px-2 py-1 text-xs font-mono-cad outline-none focus:border-cyan-400"
                            style={{
                              backgroundColor: 'var(--cad-panel-alt)',
                              borderColor: 'var(--cad-border)',
                            }}
                          >
                            {Array.from({ length: systemInfo?.cpu_count ?? 8 }, (_, i) => i + 1).map((n) => (
                              <option key={n} value={n}>
                                {n} {n === 1 ? 'thread' : 'threads'}
                              </option>
                            ))}
                          </select>
                        </div>
                        <div>
                          <label className="block text-[10.5px] mb-1" style={{ color: 'var(--cad-text-muted)' }}>
                            Random Seed
                          </label>
                          <input
                            type="number"
                            min={0}
                            step={1}
                            value={seed}
                            disabled={isSolving}
                            onChange={(e) => setSeed(Math.max(0, Math.floor(Number(e.target.value) || 0)))}
                            className="w-full rounded-lg border px-2 py-1 text-xs font-mono-cad outline-none focus:border-cyan-400"
                            style={{
                              backgroundColor: 'var(--cad-panel-alt)',
                              borderColor: 'var(--cad-border)',
                            }}
                          />
                        </div>
                      </div>

                      {/* Run / Stop Primary Actions */}
                      <div className="flex items-center gap-2 pt-1">
                        {!isSolving ? (
                          <button
                            type="button"
                            disabled={!inputData}
                            onClick={handleRunSolver}
                            className="flex-1 flex items-center justify-center gap-2 rounded-lg bg-cyan-500 px-3.5 py-2.5 text-xs font-bold text-slate-950 hover:bg-cyan-400 shadow-lg shadow-cyan-500/20 transition disabled:opacity-40"
                          >
                            <Play className="w-4 h-4 fill-current" />
                            Run Solver
                          </button>
                        ) : (
                          <button
                            type="button"
                            onClick={handleStopSolver}
                            className="flex-1 flex items-center justify-center gap-2 rounded-lg bg-rose-500 px-3.5 py-2.5 text-xs font-bold text-white hover:bg-rose-400 shadow-lg shadow-rose-500/25 transition"
                          >
                            <Square className="w-3.5 h-3.5 fill-current" />
                            Stop (Keep Best)
                          </button>
                        )}
                      </div>

                      {solverError && (
                        <div className="rounded-lg border border-rose-500/50 bg-rose-500/15 p-2 text-[11px] text-rose-700 dark:text-rose-400">
                          {solverError}
                        </div>
                      )}
                    </section>

                    {/* Compact Piece Gallery Preview right under Controls */}
                    <section className="space-y-2 pt-2 border-t" style={{ borderColor: 'var(--cad-border-subtle)' }}>
                      <div className="flex items-center justify-between text-[11px] font-semibold uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
                        <span>Set Pattern Preview</span>
                        <span className="font-mono-cad text-[10px]">
                          {summary ? `${summary.L}×${summary.W} mm` : ''}
                        </span>
                      </div>
                      <PieceGallery
                        summary={summary}
                        highlightedPieceId={highlightedPieceId}
                        onHighlightPiece={setHighlightedPieceId}
                      />
                    </section>
                  </>
                )}

                {leftTab === 'gallery' && (
                  <PieceGallery
                    summary={summary}
                    highlightedPieceId={highlightedPieceId}
                    onHighlightPiece={setHighlightedPieceId}
                  />
                )}

                {leftTab === 'constraints' && (
                  <ConstraintsPanel
                    summary={summary}
                    rotationMode={rotationMode}
                    isSolving={isSolving}
                    onRotationModeChange={setRotationMode}
                  />
                )}
              </div>
            </>
          ) : (
            <div className="flex-1 overflow-y-auto p-3">
              <VerifyPanel
                checkResult={checkResult}
                checkerEngine={systemInfo?.checker_engine ?? 'Exact Checker'}
                activeErrorIndex={activeErrorIndex}
                isVerifying={isVerifying}
                verifyErrorMsg={verifyErrorMsg}
                onVerifyFiles={handleVerifyFiles}
                onLoadBrokenDemo={handleLoadBrokenDemo}
                onDownloadBrokenFixture={handleDownloadBrokenFixture}
                onJumpToError={handleJumpToError}
              />
            </div>
          )}
        </aside>

        {/* Right Column: CAD Viewport + Collapsible Bottom Telemetry/History Drawer */}
        <div className="flex-1 flex flex-col min-w-0 min-h-0">
          {/* Primary 2D CAD Viewport */}
          <div className="flex-1 min-h-0 relative flex">
            <CadViewport
              ref={viewportRef}
              input={inputData}
              placements={placements}
              checkResult={checkResult}
              emptyHint={
                mode === 'verify'
                  ? 'Upload input.json + output.json to audit a layout'
                  : 'Press "Run Solver" to generate an optimal marker'
              }
              isDark={isDark}
              colorMode={colorMode}
              onColorModeChange={setColorMode}
              gridSpacing={gridSpacing}
              onGridSpacingChange={setGridSpacing}
              showSafetyHalo={showSafetyHalo}
              onToggleSafetyHalo={() => setShowSafetyHalo((v) => !v)}
              isolatedSetId={isolatedSetId}
              onIsolateSet={setIsolatedSetId}
              highlightedPieceId={highlightedPieceId}
              onHighlightPiece={setHighlightedPieceId}
              activeErrorIndex={activeErrorIndex}
              isSolving={isSolving}
            />
          </div>

          {/* Bottom Telemetry, Set Isolation & A/B Run History Drawer */}
          <div
            className="border-t flex flex-col shrink-0 transition-[height] bg-white dark:bg-[#0e1522] border-slate-300 dark:border-[#1e2d42] text-slate-900 dark:text-slate-100"
            style={{
              height: bottomExpanded ? '206px' : '34px',
            }}
          >
            {/* Drawer Header Tabs */}
            <div
              className="flex items-center justify-between px-3 h-[34px] border-b shrink-0 border-slate-200 dark:border-[#162234]"
            >
              <div className="flex items-center gap-1 text-[11px] font-semibold min-w-0 flex-1 overflow-x-auto whitespace-nowrap">
                <button
                  type="button"
                  onClick={() => {
                    setBottomTab('telemetry');
                    setBottomExpanded(true);
                  }}
                  className={`flex items-center gap-1.5 rounded px-2.5 py-1 transition-colors ${
                    bottomTab === 'telemetry' && bottomExpanded
                      ? 'bg-cyan-500/15 text-cyan-700 dark:text-cyan-400'
                      : 'text-slate-600 dark:text-slate-400 hover:text-slate-950 dark:hover:text-white'
                  }`}
                >
                  <Activity className="w-3.5 h-3.5" />
                  Live Telemetry &amp; Sets ({placedSetIds.length})
                </button>
                <button
                  type="button"
                  onClick={() => {
                    setBottomTab('history');
                    setBottomExpanded(true);
                  }}
                  className={`flex items-center gap-1.5 rounded px-2.5 py-1 transition-colors ${
                    bottomTab === 'history' && bottomExpanded
                      ? 'bg-cyan-500/15 text-cyan-700 dark:text-cyan-400'
                      : 'text-slate-600 dark:text-slate-400 hover:text-slate-950 dark:hover:text-white'
                  }`}
                >
                  <History className="w-3.5 h-3.5" />
                  Run History &amp; A/B Compare ({history.length})
                </button>
                <button
                  type="button"
                  onClick={() => {
                    setBottomTab('roi');
                    setBottomExpanded(true);
                  }}
                  className={`flex items-center gap-1.5 rounded px-2.5 py-1 transition-colors ${
                    bottomTab === 'roi' && bottomExpanded
                      ? 'bg-emerald-500/15 text-emerald-700 dark:text-emerald-400'
                      : 'text-slate-600 dark:text-slate-400 hover:text-slate-950 dark:hover:text-white'
                  }`}
                >
                  <Factory className="w-3.5 h-3.5" />
                  Factory ROI (PPJ)
                </button>
                <button
                  type="button"
                  onClick={() => {
                    setBottomTab('logs');
                    setBottomExpanded(true);
                  }}
                  className={`flex items-center gap-1.5 rounded px-2.5 py-1 transition-colors ${
                    bottomTab === 'logs' && bottomExpanded
                      ? 'bg-cyan-500/15 text-cyan-700 dark:text-cyan-400'
                      : 'text-slate-600 dark:text-slate-400 hover:text-slate-950 dark:hover:text-white'
                  }`}
                >
                  <Terminal className="w-3.5 h-3.5" />
                  Stream Log
                </button>
              </div>

              <button
                type="button"
                onClick={() => setBottomExpanded((v) => !v)}
                className="shrink-0 flex items-center gap-1 text-[11px] opacity-70 hover:opacity-100 px-1.5 py-0.5 rounded"
              >
                {bottomExpanded ? (
                  <>
                    Collapse <ChevronDown className="w-3.5 h-3.5" />
                  </>
                ) : (
                  <>
                    Expand <ChevronUp className="w-3.5 h-3.5" />
                  </>
                )}
              </button>
            </div>

            {/* Drawer Body */}
            {bottomExpanded && (
              <div className="flex-1 min-h-0 p-2.5 overflow-hidden">
                {bottomTab === 'telemetry' && (
                  <div className="grid grid-cols-1 lg:grid-cols-12 gap-3 h-full">
                    {/* Live Optimization Chart */}
                    <div className="lg:col-span-7 h-full min-h-0">
                      <LiveTelemetryChart
                        events={progressEvents}
                        nMax={summary?.n_max ?? 1}
                        isDark={isDark}
                        isSolving={isSolving}
                      />
                    </div>

                    {/* Interactive Complete-Set Isolation Explorer */}
                    <div
                      className="lg:col-span-5 h-full min-h-0 flex flex-col border-l pl-3"
                      style={{ borderColor: 'var(--cad-border-subtle)' }}
                    >
                      <div className="flex items-center justify-between text-[11px] mb-1.5">
                        <span className="font-semibold">Placed Sets Inspector (Click to Isolate)</span>
                        {isolatedSetId !== null && (
                          <button
                            type="button"
                            onClick={() => setIsolatedSetId(null)}
                            className="text-[10px] text-cyan-400 hover:underline"
                          >
                            Show All
                          </button>
                        )}
                      </div>
                      {placedSetIds.length === 0 ? (
                        <div className="flex-1 flex items-center justify-center text-[11px]" style={{ color: 'var(--cad-text-muted)' }}>
                          No sets placed yet.
                        </div>
                      ) : (
                        <div className="flex flex-wrap content-start gap-1.5 overflow-y-auto pr-1">
                          <button
                            type="button"
                            onClick={() => setIsolatedSetId(null)}
                            className={`rounded-md border px-2 py-1 text-[10.5px] font-mono-cad font-semibold transition ${
                              isolatedSetId === null
                                ? 'border-cyan-400 bg-cyan-500/20 text-cyan-400'
                                : 'opacity-70 hover:opacity-100'
                            }`}
                            style={{ borderColor: isolatedSetId === null ? undefined : 'var(--cad-border)' }}
                          >
                            ALL ({placedSetIds.length})
                          </button>
                          {placedSetIds.map((sid) => {
                            const isIso = isolatedSetId === sid;
                            const isInvalid = checkResult?.invalid_set_ids.includes(sid);
                            const col = getSetColor(sid);
                            return (
                              <button
                                key={sid}
                                type="button"
                                onClick={() => setIsolatedSetId(isIso ? null : sid)}
                                className={`inline-flex items-center gap-1.5 rounded-md border px-2 py-1 text-[10.5px] font-mono-cad font-semibold transition ${
                                  isIso
                                    ? 'ring-1 ring-cyan-500 bg-cyan-500/15 border-cyan-500'
                                    : isInvalid
                                      ? 'border-rose-500/60 bg-rose-500/15 text-rose-700 dark:text-rose-400'
                                      : 'hover:border-cyan-500/50'
                                }`}
                                style={{
                                  borderColor: isIso || isInvalid ? undefined : 'var(--cad-border-subtle)',
                                  backgroundColor:
                                    isIso || isInvalid ? undefined : 'var(--cad-panel-alt)',
                                }}
                              >
                                <span
                                  className="w-2 h-2 rounded-full shrink-0"
                                  style={{ backgroundColor: isInvalid ? '#f43f5e' : col }}
                                />
                                Set #{sid}
                              </button>
                            );
                          })}
                        </div>
                      )}
                    </div>
                  </div>
                )}

                {bottomTab === 'history' && (
                  <RunHistoryPanel
                    history={history}
                    activeJobId={activeJobId}
                    onSelectRun={handleSelectHistoryRun}
                  />
                )}

                {bottomTab === 'roi' && (
                  <FactoryRoiPanel
                    summary={summary}
                    checkResult={checkResult}
                    liveUtilization={liveUtil}
                  />
                )}

                {bottomTab === 'logs' && (
                  <div
                    className="h-full overflow-y-auto rounded-lg border p-2 font-mono-cad text-[11px] space-y-0.5"
                    style={{
                      backgroundColor: 'var(--cad-panel-alt)',
                      borderColor: 'var(--cad-border-subtle)',
                    }}
                  >
                    {logs.length === 0 ? (
                      <div className="opacity-50">No telemetry log entries yet.</div>
                    ) : (
                      logs.map((line, i) => (
                        <div key={i} className="leading-snug opacity-90">
                          {line}
                        </div>
                      ))
                    )}
                  </div>
                )}
              </div>
            )}
          </div>
        </div>
      </div>
      <ComplianceModal
        open={complianceOpen}
        onClose={() => setComplianceOpen(false)}
        deploymentMode={systemInfo?.deployment_mode}
      />
    </div>
  );
}
