import React, { useCallback, useEffect, useImperativeHandle, useMemo, useRef, useState } from 'react';
import {
  Crosshair,
  Eye,
  Grid3X3,
  Layers,
  Maximize2,
  Pin,
  ShieldCheck,
  X,
  ZoomIn,
  ZoomOut,
} from 'lucide-react';
import type {
  CheckerError,
  CheckResult,
  ColorMode,
  GridSpacing,
  InspectedPlacement,
  MarkerInput,
  Placement,
} from '../types';
import {
  chooseRulerStep,
  errorPoint,
  formatArea,
  formatMm,
  getPieceColor,
  getSetColor,
  hexToRgba,
  hitTestPlacements,
  preparePlacements,
} from '../utils/cadMath';

export interface CadViewportHandle {
  fitToScreen: () => void;
  zoomToPoint: (wx: number, wy: number, targetScale?: number) => void;
  zoomToTightestGap: () => void;
}

interface CadViewportProps {
  input: MarkerInput | null;
  placements: Placement[];
  checkResult: CheckResult | null;
  isDark: boolean;
  colorMode: ColorMode;
  onColorModeChange: (mode: ColorMode) => void;
  gridSpacing: GridSpacing;
  onGridSpacingChange: (spacing: GridSpacing) => void;
  showSafetyHalo: boolean;
  onToggleSafetyHalo: () => void;
  isolatedSetId: number | null;
  onIsolateSet: (setId: number | null) => void;
  highlightedPieceId: string | null;
  onHighlightPiece: (pieceId: string | null) => void;
  activeErrorIndex: number | null;
  isSolving: boolean;
  emptyHint?: string;
}

interface Camera {
  scale: number; // px per mm (strictly uniform 1:1 X and Y)
  originX: number; // screen X of world (0, 0)
  originY: number; // screen Y of world (0, 0)
}

const RULER_LEFT = 54;
const RULER_BOTTOM = 28;
const MIN_SCALE = 0.04;
const MAX_SCALE = 220;

export const CadViewport = React.forwardRef<CadViewportHandle, CadViewportProps>(
  function CadViewport(
    {
      input,
      placements,
      checkResult,
      isDark,
      colorMode,
      onColorModeChange,
      gridSpacing,
      onGridSpacingChange,
      showSafetyHalo,
      onToggleSafetyHalo,
      isolatedSetId,
      onIsolateSet,
      highlightedPieceId,
      onHighlightPiece,
      activeErrorIndex,
      isSolving,
      emptyHint,
    },
    ref,
  ) {
    const containerRef = useRef<HTMLDivElement | null>(null);
    const canvasRef = useRef<HTMLCanvasElement | null>(null);
    const minimapRef = useRef<HTMLCanvasElement | null>(null);

    const [viewportSize, setViewportSize] = useState({ width: 900, height: 520 });
    const cameraRef = useRef<Camera>({ scale: 0.14, originX: 90, originY: 420 });
    const animRef = useRef<number | null>(null);
    const pulseRafRef = useRef<number | null>(null);
    const isDraggingRef = useRef(false);
    const dragStartRef = useRef({ x: 0, y: 0, ox: 0, oy: 0, moved: false });
    const minimapDragRef = useRef(false);
    const userTransformedRef = useRef(false);

    const [cursorWorld, setCursorWorld] = useState<[number, number] | null>(null);
    const [zoomScale, setZoomScale] = useState(0.14);
    const [hoveredPiece, setHoveredPiece] = useState<InspectedPlacement | null>(null);
    const [pinnedPiece, setPinnedPiece] = useState<InspectedPlacement | null>(null);
    const [showMinimap, setShowMinimap] = useState(true);
    const [renderCount, setRenderCount] = useState(0);

    const L = input?.L ?? 6000;
    const W = input?.W ?? 1500;

    const pieceOrderMap = useMemo(() => {
      const m = new Map<string, number>();
      if (input) {
        input.pieces.forEach((p, i) => m.set(p.id, i));
      }
      return m;
    }, [input]);

    const prepared = useMemo(
      () => preparePlacements(input, placements),
      [input, placements],
    );

    const invalidSetIds = useMemo(
      () => new Set<number>(checkResult?.invalid_set_ids ?? []),
      [checkResult],
    );

    const errors: CheckerError[] = useMemo(
      () => checkResult?.errors ?? [],
      [checkResult],
    );

    const tightestGap = checkResult?.tightest_gap ?? null;

    const computeFitCamera = useCallback(
      (vw: number, vh: number): Camera => {
        const plotW = Math.max(120, vw - RULER_LEFT - 24);
        const plotH = Math.max(120, vh - RULER_BOTTOM - 78);
        const pad = 28;
        const scale = Math.max(
          MIN_SCALE,
          Math.min((plotW - pad * 2) / Math.max(1, L), (plotH - pad * 2) / Math.max(1, W)),
        );
        const sheetW = L * scale;
        const sheetH = W * scale;
        const originX = RULER_LEFT + (plotW - sheetW) * 0.5 + 12;
        const originY = 68 + (plotH - sheetH) * 0.5 + sheetH;
        return { scale, originX, originY };
      },
      [L, W],
    );

    const animateCameraTo = useCallback((target: Camera, durationMs = 340) => {
      if (animRef.current !== null) {
        cancelAnimationFrame(animRef.current);
        animRef.current = null;
      }
      const start = { ...cameraRef.current };
      const t0 = performance.now();
      const step = (now: number) => {
        const raw = Math.min(1, (now - t0) / durationMs);
        const ease = 1 - Math.pow(1 - raw, 3);
        cameraRef.current = {
          scale: start.scale + (target.scale - start.scale) * ease,
          originX: start.originX + (target.originX - start.originX) * ease,
          originY: start.originY + (target.originY - start.originY) * ease,
        };
        setZoomScale(cameraRef.current.scale);
        setRenderCount((c) => c + 1);
        if (raw < 1) {
          animRef.current = requestAnimationFrame(step);
        } else {
          animRef.current = null;
        }
      };
      animRef.current = requestAnimationFrame(step);
    }, []);

    const fitToScreen = useCallback(() => {
      userTransformedRef.current = false;
      const target = computeFitCamera(viewportSize.width, viewportSize.height);
      animateCameraTo(target, 280);
    }, [animateCameraTo, computeFitCamera, viewportSize]);

    const zoomToPoint = useCallback(
      (wx: number, wy: number, targetScale = 18) => {
        userTransformedRef.current = true;
        const clampedScale = Math.max(MIN_SCALE, Math.min(MAX_SCALE, targetScale));
        const plotCenterX = RULER_LEFT + (viewportSize.width - RULER_LEFT) * 0.5;
        const plotCenterY = (viewportSize.height - RULER_BOTTOM) * 0.5 + 10;
        const target: Camera = {
          scale: clampedScale,
          originX: plotCenterX - wx * clampedScale,
          originY: plotCenterY + wy * clampedScale,
        };
        animateCameraTo(target, 420);
      },
      [animateCameraTo, viewportSize],
    );

    const zoomToTightestGap = useCallback(() => {
      if (!tightestGap) return;
      const [mx, my] = tightestGap.midpoint;
      const dist = Math.max(0.5, tightestGap.distance_mm);
      // Scale so the gap is clearly legible (~26-48 px wide!)
      const idealScale = Math.min(85, Math.max(18, 42 / dist));
      zoomToPoint(mx, my, idealScale);
    }, [tightestGap, zoomToPoint]);

    useImperativeHandle(
      ref,
      () => ({
        fitToScreen,
        zoomToPoint,
        zoomToTightestGap,
      }),
      [fitToScreen, zoomToPoint, zoomToTightestGap],
    );

    // ResizeObserver for crisp HiDPI responsiveness (measure immediately + on resize)
    useEffect(() => {
      const el = containerRef.current;
      if (!el) return;
      const syncSize = (width: number, height: number) => {
        const w = Math.floor(width);
        const h = Math.floor(height);
        if (w > 20 && h > 20) {
          setViewportSize((prev) => (prev.width === w && prev.height === h ? prev : { width: w, height: h }));
        }
      };
      const initRect = el.getBoundingClientRect();
      syncSize(initRect.width, initRect.height);
      const ro = new ResizeObserver((entries) => {
        for (const entry of entries) {
          syncSize(entry.contentRect.width, entry.contentRect.height);
        }
      });
      ro.observe(el);
      return () => ro.disconnect();
    }, []);

    // Refit automatically when fabric L/W changes
    useEffect(() => {
      userTransformedRef.current = false;
      const target = computeFitCamera(viewportSize.width, viewportSize.height);
      cameraRef.current = target;
      setZoomScale(target.scale);
      setPinnedPiece(null);
      setRenderCount((c) => c + 1);
      // eslint-disable-next-line react-hooks/exhaustive-deps
    }, [L, W]);

    // Auto-fit when actual container size resolves or resizes (until user manually pans/zooms)
    useEffect(() => {
      if (!userTransformedRef.current && viewportSize.width > 100 && viewportSize.height > 100) {
        const target = computeFitCamera(viewportSize.width, viewportSize.height);
        cameraRef.current = target;
        setZoomScale(target.scale);
        setRenderCount((c) => c + 1);
      }
    }, [computeFitCamera, viewportSize]);

    // Clean up animation frames on unmount
    useEffect(() => {
      return () => {
        if (animRef.current !== null) cancelAnimationFrame(animRef.current);
        if (pulseRafRef.current !== null) cancelAnimationFrame(pulseRafRef.current);
      };
    }, []);

    // Lightweight pulse loop ONLY when error markers are visible
    useEffect(() => {
      if (errors.length === 0) {
        if (pulseRafRef.current !== null) {
          cancelAnimationFrame(pulseRafRef.current);
          pulseRafRef.current = null;
        }
        return;
      }
      let active = true;
      const loop = () => {
        if (!active) return;
        setRenderCount((c) => c + 1);
        pulseRafRef.current = requestAnimationFrame(loop);
      };
      pulseRafRef.current = requestAnimationFrame(loop);
      return () => {
        active = false;
        if (pulseRafRef.current !== null) cancelAnimationFrame(pulseRafRef.current);
      };
    }, [errors.length]);

    // Draw main HiDPI Canvas
    const drawMainCanvas = useCallback(() => {
      const canvas = canvasRef.current;
      if (!canvas) return;
      const ctx = canvas.getContext('2d');
      if (!ctx) return;

      const dpr = Math.min(window.devicePixelRatio || 1, 2.5);
      const vw = viewportSize.width;
      const vh = viewportSize.height;
      if (canvas.width !== Math.floor(vw * dpr) || canvas.height !== Math.floor(vh * dpr)) {
        canvas.width = Math.floor(vw * dpr);
        canvas.height = Math.floor(vh * dpr);
      }

      ctx.save();
      ctx.scale(dpr, dpr);

      const cam = cameraRef.current;
      const wxToSx = (wx: number) => cam.originX + wx * cam.scale;
      const wyToSy = (wy: number) => cam.originY - wy * cam.scale;

      // 1. Background
      ctx.fillStyle = isDark ? '#070b11' : '#e2e8f0';
      ctx.fillRect(0, 0, vw, vh);

      // Clip plotting area (excluding left & bottom rulers)
      const plotX = RULER_LEFT;
      const plotY = 0;
      const plotW = vw - RULER_LEFT;
      const plotH = vh - RULER_BOTTOM;

      ctx.save();
      ctx.beginPath();
      ctx.rect(plotX, plotY, plotW, plotH);
      ctx.clip();

      // Visible world bounds for frustum culling
      const visMinX = (plotX - cam.originX) / cam.scale;
      const visMaxX = (plotX + plotW - cam.originX) / cam.scale;
      const visMinY = (cam.originY - (plotY + plotH)) / cam.scale;
      const visMaxY = (cam.originY - plotY) / cam.scale;

      // 2. Fabric Sheet [0, L] x [0, W]
      const sheetX0 = wxToSx(0);
      const sheetYTop = wyToSy(W);
      const sheetW = L * cam.scale;
      const sheetH = W * cam.scale;

      // Subtle sheet drop shadow
      ctx.save();
      ctx.shadowColor = isDark ? 'rgba(0,0,0,0.65)' : 'rgba(15,23,42,0.18)';
      ctx.shadowBlur = 18;
      ctx.shadowOffsetY = 4;
      ctx.fillStyle = isDark ? '#0f1826' : '#ffffff';
      ctx.fillRect(sheetX0, sheetYTop, sheetW, sheetH);
      ctx.restore();

      // 3. CAD Grid inside fabric sheet
      if (gridSpacing > 0) {
        ctx.save();
        ctx.beginPath();
        ctx.rect(sheetX0, sheetYTop, sheetW, sheetH);
        ctx.clip();

        const step = gridSpacing;
        const startX = Math.max(step, Math.floor(Math.max(0, visMinX) / step) * step);
        const endX = Math.min(L, Math.ceil(visMaxX / step) * step);
        const startY = Math.max(step, Math.floor(Math.max(0, visMinY) / step) * step);
        const endY = Math.min(W, Math.ceil(visMaxY / step) * step);

        ctx.lineWidth = 1;
        for (let gx = startX; gx < endX; gx += step) {
          const isMajor = gx % 500 === 0;
          ctx.strokeStyle = isDark
            ? isMajor
              ? 'rgba(148, 163, 184, 0.16)'
              : 'rgba(148, 163, 184, 0.07)'
            : isMajor
              ? 'rgba(100, 116, 139, 0.24)'
              : 'rgba(100, 116, 139, 0.11)';
          const sx = Math.round(wxToSx(gx)) + 0.5;
          ctx.beginPath();
          ctx.moveTo(sx, Math.max(plotY, sheetYTop));
          ctx.lineTo(sx, Math.min(plotY + plotH, sheetYTop + sheetH));
          ctx.stroke();
        }
        for (let gy = startY; gy < endY; gy += step) {
          const isMajor = gy % 500 === 0;
          ctx.strokeStyle = isDark
            ? isMajor
              ? 'rgba(148, 163, 184, 0.16)'
              : 'rgba(148, 163, 184, 0.07)'
            : isMajor
              ? 'rgba(100, 116, 139, 0.24)'
              : 'rgba(100, 116, 139, 0.11)';
          const sy = Math.round(wyToSy(gy)) + 0.5;
          ctx.beginPath();
          ctx.moveTo(Math.max(plotX, sheetX0), sy);
          ctx.lineTo(Math.min(plotX + plotW, sheetX0 + sheetW), sy);
          ctx.stroke();
        }

        // Precision 1 mm micro-grid automatically appears at high zoom (>= 14 px/mm)
        if (cam.scale >= 14) {
          const microAlpha = Math.min(0.22, (cam.scale - 14) / 80);
          ctx.strokeStyle = isDark
            ? `rgba(6, 182, 212, ${microAlpha.toFixed(3)})`
            : `rgba(2, 132, 199, ${microAlpha.toFixed(3)})`;
          ctx.lineWidth = 0.75;
          const mx0 = Math.max(0, Math.floor(visMinX));
          const mx1 = Math.min(L, Math.ceil(visMaxX));
          const my0 = Math.max(0, Math.floor(visMinY));
          const my1 = Math.min(W, Math.ceil(visMaxY));
          if (mx1 - mx0 < 220 && my1 - my0 < 220) {
            ctx.beginPath();
            for (let gx = mx0; gx <= mx1; gx += 1) {
              const sx = wxToSx(gx);
              ctx.moveTo(sx, Math.max(plotY, sheetYTop));
              ctx.lineTo(sx, Math.min(plotY + plotH, sheetYTop + sheetH));
            }
            for (let gy = my0; gy <= my1; gy += 1) {
              const sy = wyToSy(gy);
              ctx.moveTo(Math.max(plotX, sheetX0), sy);
              ctx.lineTo(Math.min(plotX + plotW, sheetX0 + sheetW), sy);
            }
            ctx.stroke();
          }
        }
        ctx.restore();
      }

      // Sheet perimeter border
      ctx.strokeStyle = isDark ? '#334155' : '#475569';
      ctx.lineWidth = 1.5;
      ctx.strokeRect(sheetX0, sheetYTop, sheetW, sheetH);

      // Origin (0,0) Axis Indicator Trihedron at bottom-left of fabric
      const oSx = wxToSx(0);
      const oSy = wyToSy(0);
      if (oSx >= plotX - 40 && oSx <= plotX + plotW + 40 && oSy >= plotY - 40 && oSy <= plotY + plotH + 40) {
        ctx.save();
        ctx.lineWidth = 2;
        // +X arrow (right)
        ctx.strokeStyle = '#10b981';
        ctx.beginPath();
        ctx.moveTo(oSx, oSy);
        ctx.lineTo(oSx + 26, oSy);
        ctx.stroke();
        // +Y arrow (UP!)
        ctx.strokeStyle = '#f59e0b';
        ctx.beginPath();
        ctx.moveTo(oSx, oSy);
        ctx.lineTo(oSx, oSy - 26);
        ctx.stroke();
        ctx.fillStyle = isDark ? '#e2e8f0' : '#0f172a';
        ctx.beginPath();
        ctx.arc(oSx, oSy, 3, 0, Math.PI * 2);
        ctx.fill();
        ctx.font = '600 9px "JetBrains Mono", monospace';
        ctx.fillStyle = '#10b981';
        ctx.fillText('+X', oSx + 29, oSy + 3);
        ctx.fillStyle = '#f59e0b';
        ctx.fillText('+Y', oSx - 7, oSy - 30);
        ctx.restore();
      }

      // Helper to trace a prepared piece path in screen coordinates
      const tracePiece = (p: (typeof prepared)[number]) => {
        ctx.beginPath();
        if (p.kind === 'circle') {
          ctx.arc(wxToSx(p.center[0]), wyToSy(p.center[1]), p.radius * cam.scale, 0, Math.PI * 2);
        } else if (p.vertices && p.vertices.length >= 3) {
          ctx.moveTo(wxToSx(p.vertices[0][0]), wyToSy(p.vertices[0][1]));
          for (let k = 1; k < p.vertices.length; k++) {
            ctx.lineTo(wxToSx(p.vertices[k][0]), wyToSy(p.vertices[k][1]));
          }
          ctx.closePath();
        }
      };

      const activeFocusIdx = pinnedPiece?.index ?? hoveredPiece?.index ?? null;
      const tightA = tightestGap?.piece_a ?? -1;
      const tightB = tightestGap?.piece_b ?? -1;

      // 4. Optional 0.5 mm Safety Halo Pass (drawn underneath pieces so outer 0.5mm Minkowski buffer is exact!)
      if (showSafetyHalo && prepared.length > 0) {
        ctx.save();
        ctx.lineJoin = 'round';
        ctx.lineCap = 'round';
        // Total stroke width = 1.0 mm -> 0.5 mm outward + 0.5 mm inward; piece fill covers inward half!
        const haloStrokePx = Math.max(1.0, 1.0 * cam.scale);
        ctx.lineWidth = haloStrokePx;
        for (let i = 0; i < prepared.length; i++) {
          const p = prepared[i];
          if (
            p.bbox[2] + 1 < visMinX ||
            p.bbox[0] - 1 > visMaxX ||
            p.bbox[3] + 1 < visMinY ||
            p.bbox[1] - 1 > visMaxY
          ) {
            continue;
          }
          const dimmed =
            (isolatedSetId !== null && p.setId !== isolatedSetId) ||
            (highlightedPieceId !== null && p.pieceId !== highlightedPieceId);
          if (dimmed) continue;
          const isInvalid = invalidSetIds.has(p.setId);
          ctx.strokeStyle = isInvalid
            ? 'rgba(244, 63, 94, 0.34)'
            : isDark
              ? 'rgba(245, 158, 11, 0.30)'
              : 'rgba(217, 119, 6, 0.28)';
          tracePiece(p);
          ctx.stroke();
        }
        ctx.restore();
      }

      // 5. Render All Placed Pieces (with frustum culling)
      for (let i = 0; i < prepared.length; i++) {
        const p = prepared[i];
        if (
          p.bbox[2] < visMinX ||
          p.bbox[0] > visMaxX ||
          p.bbox[3] < visMinY ||
          p.bbox[1] > visMaxY
        ) {
          continue;
        }

        const baseColor =
          colorMode === 'set' ? getSetColor(p.setId) : getPieceColor(p.pieceId, pieceOrderMap);
        const isInvalid = invalidSetIds.has(p.setId);
        const isDimmed =
          (isolatedSetId !== null && p.setId !== isolatedSetId) ||
          (highlightedPieceId !== null && p.pieceId !== highlightedPieceId);
        const isSelected = activeFocusIdx === p.index;
        const isTightPair =
          tightestGap !== null && (p.index === tightA || p.index === tightB) && cam.scale >= 4;

        // If Safety Halo is on, paint an opaque sheet backdrop inside piece so ONLY outer 0.5mm halo shows
        if (showSafetyHalo && !isDimmed) {
          ctx.fillStyle = isDark ? '#0f1826' : '#ffffff';
          tracePiece(p);
          ctx.fill();
        }

        const fillAlpha = isDimmed
          ? 0.05
          : isSelected
            ? isDark
              ? 0.48
              : 0.38
            : isDark
              ? 0.28
              : 0.22;

        ctx.fillStyle = isInvalid && !isDimmed
          ? hexToRgba('#f43f5e', isSelected ? 0.42 : 0.24)
          : hexToRgba(baseColor, fillAlpha);

        tracePiece(p);
        ctx.fill();

        // Crisp stroke contour
        ctx.save();
        if (isInvalid && !isDimmed) {
          ctx.strokeStyle = '#f43f5e';
          ctx.lineWidth = isSelected ? 2.4 : 1.4;
          ctx.setLineDash([5, 3]);
        } else if (isSelected) {
          ctx.strokeStyle = isDark ? '#f8fafc' : '#0f172a';
          ctx.lineWidth = 2.2;
        } else if (isTightPair) {
          ctx.strokeStyle = '#f59e0b';
          ctx.lineWidth = 2.0;
        } else {
          ctx.strokeStyle = isDimmed ? hexToRgba(baseColor, 0.22) : baseColor;
          ctx.lineWidth = isDimmed ? 0.7 : Math.min(1.6, Math.max(0.9, cam.scale * 0.6));
        }
        ctx.stroke();
        ctx.restore();

        // Draw subtle piece label when zoomed in enough
        const bwPx = (p.bbox[2] - p.bbox[0]) * cam.scale;
        const bhPx = (p.bbox[3] - p.bbox[1]) * cam.scale;
        if (!isDimmed && bwPx > 46 && bhPx > 22) {
          const cx = wxToSx(p.center[0]);
          const cy = wyToSy(p.center[1]);
          ctx.font = '600 10px "JetBrains Mono", monospace';
          ctx.textAlign = 'center';
          ctx.textBaseline = 'middle';
          ctx.fillStyle = isDark ? 'rgba(241, 245, 249, 0.88)' : 'rgba(15, 23, 42, 0.85)';
          const txt = bwPx > 82 ? `S${p.setId}·${p.pieceId}` : `S${p.setId}`;
          ctx.fillText(txt, cx, cy);
        }
      }

      // 6. Tightest Gap Precision Caliper Overlay
      if (tightestGap) {
        const [ax, ay] = tightestGap.point_a;
        const [bx, by] = tightestGap.point_b;
        const sax = wxToSx(ax);
        const say = wyToSy(ay);
        const sbx = wxToSx(bx);
        const sby = wyToSy(by);
        const smx = (sax + sbx) * 0.5;
        const smy = (say + sby) * 0.5;
        const isGapOk = tightestGap.distance_mm >= 1.0 - 1e-6;
        const caliperColor = isGapOk ? '#f59e0b' : '#f43f5e';

        ctx.save();
        // Caliper line between exact closest points
        ctx.strokeStyle = caliperColor;
        ctx.lineWidth = 2.2;
        ctx.beginPath();
        ctx.moveTo(sax, say);
        ctx.lineTo(sbx, sby);
        ctx.stroke();

        // Endpoint dots
        ctx.fillStyle = caliperColor;
        ctx.beginPath();
        ctx.arc(sax, say, 3.2, 0, Math.PI * 2);
        ctx.arc(sbx, sby, 3.2, 0, Math.PI * 2);
        ctx.fill();

        // Subtle locator ring at overview zoom, detailed caliper pill at medium/high zoom
        if (cam.scale < 4) {
          ctx.strokeStyle = hexToRgba(caliperColor, 0.85);
          ctx.lineWidth = 1.6;
          ctx.setLineDash([3, 2]);
          ctx.beginPath();
          ctx.arc(smx, smy, 11, 0, Math.PI * 2);
          ctx.stroke();
        } else {
          const label = `GAP ${tightestGap.distance_mm.toFixed(4)} mm`;
          ctx.font = '700 11px "JetBrains Mono", monospace';
          const tw = ctx.measureText(label).width;
          const pillW = tw + 14;
          const pillH = 22;
          let bxPill = smx + 12;
          if (bxPill + pillW > plotX + plotW - 6) {
            bxPill = Math.max(plotX + 6, smx - 12 - pillW);
          }
          const byPill = Math.max(plotY + 6, Math.min(plotY + plotH - pillH - 6, smy - 24));
          ctx.fillStyle = isDark ? 'rgba(15, 23, 42, 0.94)' : 'rgba(255, 255, 255, 0.96)';
          ctx.strokeStyle = caliperColor;
          ctx.lineWidth = 1.4;
          ctx.beginPath();
          ctx.roundRect(bxPill, byPill, pillW, pillH, 4);
          ctx.fill();
          ctx.stroke();
          ctx.fillStyle = isDark ? caliperColor : isGapOk ? '#b45309' : '#be123c';
          ctx.textAlign = 'left';
          ctx.textBaseline = 'middle';
          ctx.fillText(label, bxPill + 7, byPill + 11);
        }
        ctx.restore();
      }

      // 7. Animated Pulsing Error Markers (Verify Mode / Violations)
      if (errors.length > 0) {
        const pulse = 0.5 + 0.5 * Math.sin(performance.now() * 0.008);
        ctx.save();
        for (let i = 0; i < Math.min(errors.length, 80); i++) {
          const err = errors[i];
          const pt = errorPoint(err);
          if (!pt) continue; // sheet-level error: listed in the panel, no marker
          const [ex, ey] = pt;
          const sx = wxToSx(ex);
          const sy = wyToSy(ey);
          const isActive = activeErrorIndex === i;

          // Outer pulsing ring
          const outerR = (isActive ? 18 : 12) + pulse * 10;
          ctx.strokeStyle = `rgba(244, 63, 94, ${(0.85 - pulse * 0.55).toFixed(2)})`;
          ctx.lineWidth = isActive ? 2.8 : 2;
          ctx.beginPath();
          ctx.arc(sx, sy, outerR, 0, Math.PI * 2);
          ctx.stroke();

          // Inner solid reticle
          ctx.fillStyle = 'rgba(244, 63, 94, 0.25)';
          ctx.beginPath();
          ctx.arc(sx, sy, isActive ? 9 : 7, 0, Math.PI * 2);
          ctx.fill();

          ctx.strokeStyle = '#f43f5e';
          ctx.lineWidth = 2;
          ctx.beginPath();
          ctx.moveTo(sx - 6, sy);
          ctx.lineTo(sx + 6, sy);
          ctx.moveTo(sx, sy - 6);
          ctx.lineTo(sx, sy + 6);
          ctx.stroke();

          // Error badge label (clamped cleanly inside plot bounds so edge errors never clip)
          const tag = `#${i + 1} ${err.code}`;
          ctx.font = '700 10px "JetBrains Mono", monospace';
          const tw = ctx.measureText(tag).width;
          const badgeW = tw + 10;
          const badgeH = 18;
          let bx = sx + 12;
          if (bx + badgeW > plotX + plotW - 6) {
            bx = Math.max(plotX + 6, sx - 12 - badgeW);
          }
          const by = Math.max(plotY + 6, Math.min(plotY + plotH - badgeH - 6, sy - 18));
          ctx.fillStyle = '#e11d48';
          ctx.beginPath();
          ctx.roundRect(bx, by, badgeW, badgeH, 3);
          ctx.fill();
          ctx.fillStyle = '#ffffff';
          ctx.textAlign = 'left';
          ctx.textBaseline = 'middle';
          ctx.fillText(tag, bx + 5, by + badgeH * 0.5);
        }
        ctx.restore();
      }

      // Subtle empty-state hint inside sheet when no placements yet
      if (prepared.length === 0 && !isSolving) {
        ctx.save();
        ctx.fillStyle = isDark ? 'rgba(148, 163, 184, 0.45)' : 'rgba(71, 85, 105, 0.55)';
        const hint = `Fabric Sheet ${L} × ${W} mm — ${emptyHint ?? 'Press "Run Solver" to generate an optimal marker'}`;
        // shrink to fit the sheet so the hint never runs into the axis arrows on narrow screens
        const maxW = Math.max(60, Math.abs(wxToSx(L) - wxToSx(0)) - 24);
        let fontPx = 13;
        ctx.font = `500 ${fontPx}px "Inter", system-ui, sans-serif`;
        while (fontPx > 9 && ctx.measureText(hint).width > maxW) {
          fontPx -= 1;
          ctx.font = `500 ${fontPx}px "Inter", system-ui, sans-serif`;
        }
        ctx.textAlign = 'center';
        ctx.textBaseline = 'middle';
        ctx.fillText(hint, wxToSx(L * 0.5), wyToSy(W * 0.5));
        ctx.restore();
      }

      ctx.restore(); // end plot clip

      // 8. Precision Millimeter Rulers (Left: Y-up 0->W, Bottom: X-right 0->L)
      const rulerBg = isDark ? '#0b111c' : '#f1f5f9';
      const rulerBorder = isDark ? '#1e2d42' : '#cbd5e1';
      const rulerText = isDark ? '#94a3b8' : '#475569';
      const tickColor = isDark ? '#475569' : '#94a3b8';

      // Left Y ruler background
      ctx.fillStyle = rulerBg;
      ctx.fillRect(0, 0, RULER_LEFT, vh - RULER_BOTTOM);
      // Bottom X ruler background
      ctx.fillRect(RULER_LEFT, vh - RULER_BOTTOM, vw - RULER_LEFT, RULER_BOTTOM);
      // Corner box
      ctx.fillStyle = isDark ? '#0e1624' : '#e2e8f0';
      ctx.fillRect(0, vh - RULER_BOTTOM, RULER_LEFT, RULER_BOTTOM);

      ctx.strokeStyle = rulerBorder;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(RULER_LEFT + 0.5, 0);
      ctx.lineTo(RULER_LEFT + 0.5, vh - RULER_BOTTOM);
      ctx.moveTo(0, vh - RULER_BOTTOM + 0.5);
      ctx.lineTo(vw, vh - RULER_BOTTOM + 0.5);
      ctx.stroke();

      // Corner label "mm"
      ctx.fillStyle = rulerText;
      ctx.font = '600 9px "JetBrains Mono", monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'middle';
      ctx.fillText('mm ↑', RULER_LEFT * 0.5, vh - RULER_BOTTOM * 0.5);

      const { major, minor } = chooseRulerStep(cam.scale);

      // X Ruler ticks (bottom, 0 -> L going right)
      ctx.save();
      ctx.beginPath();
      ctx.rect(RULER_LEFT, vh - RULER_BOTTOM, vw - RULER_LEFT, RULER_BOTTOM);
      ctx.clip();
      const xStart = Math.floor(visMinX / minor) * minor;
      const xEnd = Math.ceil(visMaxX / minor) * minor;
      ctx.font = '500 10px "JetBrains Mono", monospace';
      ctx.textAlign = 'center';
      ctx.textBaseline = 'top';
      for (let x = xStart; x <= xEnd + 1e-6; x += minor) {
        const sx = wxToSx(x);
        if (sx < RULER_LEFT - 10 || sx > vw + 10) continue;
        const isMajor = Math.abs(Math.round(x / major) * major - x) < minor * 0.05;
        ctx.strokeStyle = isMajor ? rulerText : tickColor;
        ctx.beginPath();
        ctx.moveTo(Math.round(sx) + 0.5, vh - RULER_BOTTOM);
        ctx.lineTo(Math.round(sx) + 0.5, vh - RULER_BOTTOM + (isMajor ? 8 : 4));
        ctx.stroke();
        if (isMajor) {
          ctx.fillStyle = x >= 0 && x <= L ? (isDark ? '#cbd5e1' : '#1e293b') : rulerText;
          const label = major < 1 ? x.toFixed(1) : String(Math.round(x));
          ctx.fillText(label, sx, vh - RULER_BOTTOM + 10);
        }
      }
      // Live cursor indicator on X ruler
      if (cursorWorld) {
        const csx = wxToSx(cursorWorld[0]);
        if (csx >= RULER_LEFT && csx <= vw) {
          ctx.strokeStyle = '#06b6d4';
          ctx.lineWidth = 1.5;
          ctx.beginPath();
          ctx.moveTo(csx, vh - RULER_BOTTOM);
          ctx.lineTo(csx, vh - RULER_BOTTOM + 12);
          ctx.stroke();
        }
      }
      ctx.restore();

      // Y Ruler ticks (left, 0 -> W going UP!)
      ctx.save();
      ctx.beginPath();
      ctx.rect(0, 0, RULER_LEFT, vh - RULER_BOTTOM);
      ctx.clip();
      const yStart = Math.floor(visMinY / minor) * minor;
      const yEnd = Math.ceil(visMaxY / minor) * minor;
      ctx.font = '500 10px "JetBrains Mono", monospace';
      ctx.textAlign = 'right';
      ctx.textBaseline = 'middle';
      for (let y = yStart; y <= yEnd + 1e-6; y += minor) {
        const sy = wyToSy(y);
        if (sy < -10 || sy > vh - RULER_BOTTOM + 10) continue;
        const isMajor = Math.abs(Math.round(y / major) * major - y) < minor * 0.05;
        ctx.strokeStyle = isMajor ? rulerText : tickColor;
        ctx.beginPath();
        ctx.moveTo(RULER_LEFT, Math.round(sy) + 0.5);
        ctx.lineTo(RULER_LEFT - (isMajor ? 8 : 4), Math.round(sy) + 0.5);
        ctx.stroke();
        if (isMajor) {
          ctx.fillStyle = y >= 0 && y <= W ? (isDark ? '#cbd5e1' : '#1e293b') : rulerText;
          const label = major < 1 ? y.toFixed(1) : String(Math.round(y));
          ctx.fillText(label, RULER_LEFT - 10, sy);
        }
      }
      // Live cursor indicator on Y ruler
      if (cursorWorld) {
        const csy = wyToSy(cursorWorld[1]);
        if (csy >= 0 && csy <= vh - RULER_BOTTOM) {
          ctx.strokeStyle = '#f59e0b';
          ctx.lineWidth = 1.5;
          ctx.beginPath();
          ctx.moveTo(RULER_LEFT - 12, csy);
          ctx.lineTo(RULER_LEFT, csy);
          ctx.stroke();
        }
      }
      ctx.restore();

      ctx.restore(); // end DPR scale
    }, [
      L,
      W,
      activeErrorIndex,
      colorMode,
      cursorWorld,
      errors,
      gridSpacing,
      highlightedPieceId,
      hoveredPiece,
      invalidSetIds,
      isDark,
      isSolving,
      emptyHint,
      isolatedSetId,
      pieceOrderMap,
      pinnedPiece,
      prepared,
      showSafetyHalo,
      tightestGap,
      viewportSize,
    ]);

    // Draw Minimap Canvas
    const drawMinimap = useCallback(() => {
      if (!showMinimap) return;
      const mc = minimapRef.current;
      if (!mc) return;
      const ctx = mc.getContext('2d');
      if (!ctx) return;

      const mw = 210;
      const mh = Math.max(52, Math.min(96, Math.round((mw * W) / Math.max(1, L))));
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      if (mc.width !== mw * dpr || mc.height !== mh * dpr) {
        mc.width = mw * dpr;
        mc.height = mh * dpr;
        mc.style.width = `${mw}px`;
        mc.style.height = `${mh}px`;
      }

      ctx.save();
      ctx.scale(dpr, dpr);

      const pad = 6;
      const sc = Math.min((mw - pad * 2) / Math.max(1, L), (mh - pad * 2) / Math.max(1, W));
      const ox = (mw - L * sc) * 0.5;
      const oy = (mh - W * sc) * 0.5 + W * sc;

      const mx = (wx: number) => ox + wx * sc;
      const my = (wy: number) => oy - wy * sc;

      ctx.fillStyle = isDark ? '#0b1220' : '#f8fafc';
      ctx.fillRect(0, 0, mw, mh);

      // Fabric rect
      ctx.fillStyle = isDark ? '#131f33' : '#ffffff';
      ctx.strokeStyle = isDark ? '#334155' : '#94a3b8';
      ctx.lineWidth = 1;
      ctx.fillRect(mx(0), my(W), L * sc, W * sc);
      ctx.strokeRect(mx(0), my(W), L * sc, W * sc);

      // Simplified pieces
      for (let i = 0; i < prepared.length; i++) {
        const p = prepared[i];
        const col =
          colorMode === 'set' ? getSetColor(p.setId) : getPieceColor(p.pieceId, pieceOrderMap);
        const dim =
          (isolatedSetId !== null && p.setId !== isolatedSetId) ||
          (highlightedPieceId !== null && p.pieceId !== highlightedPieceId);
        ctx.fillStyle = invalidSetIds.has(p.setId)
          ? 'rgba(244,63,94,0.65)'
          : hexToRgba(col, dim ? 0.14 : 0.65);

        ctx.beginPath();
        if (p.kind === 'circle') {
          ctx.arc(mx(p.center[0]), my(p.center[1]), Math.max(1, p.radius * sc), 0, Math.PI * 2);
        } else if (p.vertices && p.vertices.length >= 3) {
          ctx.moveTo(mx(p.vertices[0][0]), my(p.vertices[0][1]));
          for (let k = 1; k < p.vertices.length; k++) {
            ctx.lineTo(mx(p.vertices[k][0]), my(p.vertices[k][1]));
          }
          ctx.closePath();
        }
        ctx.fill();
      }

      // Error dots on minimap
      if (errors.length > 0) {
        ctx.fillStyle = '#f43f5e';
        for (const err of errors.slice(0, 50)) {
          const pt = errorPoint(err);
          if (!pt) continue;
          ctx.beginPath();
          ctx.arc(mx(pt[0]), my(pt[1]), 2.6, 0, Math.PI * 2);
          ctx.fill();
        }
      }

      // Current viewport rectangle
      const cam = cameraRef.current;
      const plotW = viewportSize.width - RULER_LEFT;
      const plotH = viewportSize.height - RULER_BOTTOM;
      const vMinX = (RULER_LEFT - cam.originX) / cam.scale;
      const vMaxX = (RULER_LEFT + plotW - cam.originX) / cam.scale;
      const vMinY = (cam.originY - plotH) / cam.scale;
      const vMaxY = cam.originY / cam.scale;

      const rx = mx(vMinX);
      const ry = my(vMaxY);
      const rw = (vMaxX - vMinX) * sc;
      const rh = (vMaxY - vMinY) * sc;

      ctx.strokeStyle = '#06b6d4';
      ctx.fillStyle = 'rgba(6, 182, 212, 0.12)';
      ctx.lineWidth = 1.4;
      ctx.fillRect(rx, ry, rw, rh);
      ctx.strokeRect(rx, ry, rw, rh);

      ctx.restore();
    }, [
      L,
      W,
      colorMode,
      errors,
      highlightedPieceId,
      invalidSetIds,
      isDark,
      isolatedSetId,
      pieceOrderMap,
      prepared,
      showMinimap,
      viewportSize,
    ]);

    useEffect(() => {
      drawMainCanvas();
      drawMinimap();
    }, [drawMainCanvas, drawMinimap, renderCount]);

    // Mouse wheel cursor-anchored zoom
    const handleWheel = useCallback((e: React.WheelEvent<HTMLCanvasElement>) => {
      e.preventDefault();
      userTransformedRef.current = true;
      if (animRef.current !== null) {
        cancelAnimationFrame(animRef.current);
        animRef.current = null;
      }
      const rect = e.currentTarget.getBoundingClientRect();
      const sx = e.clientX - rect.left;
      const sy = e.clientY - rect.top;

      const cam = cameraRef.current;
      const wx = (sx - cam.originX) / cam.scale;
      const wy = (cam.originY - sy) / cam.scale;

      const factor = e.deltaY < 0 ? 1.18 : 1 / 1.18;
      const nextScale = Math.max(MIN_SCALE, Math.min(MAX_SCALE, cam.scale * factor));

      cameraRef.current = {
        scale: nextScale,
        originX: sx - wx * nextScale,
        originY: sy + wy * nextScale,
      };
      setZoomScale(nextScale);
      setRenderCount((c) => c + 1);
    }, []);

    const handleMouseDown = useCallback((e: React.MouseEvent<HTMLCanvasElement>) => {
      if (e.button !== 0 && e.button !== 1) return;
      if (animRef.current !== null) {
        cancelAnimationFrame(animRef.current);
        animRef.current = null;
      }
      isDraggingRef.current = true;
      dragStartRef.current = {
        x: e.clientX,
        y: e.clientY,
        ox: cameraRef.current.originX,
        oy: cameraRef.current.originY,
        moved: false,
      };
    }, []);

    const handleMouseMove = useCallback(
      (e: React.MouseEvent<HTMLCanvasElement>) => {
        const rect = e.currentTarget.getBoundingClientRect();
        const sx = e.clientX - rect.left;
        const sy = e.clientY - rect.top;

        if (isDraggingRef.current) {
          const dx = e.clientX - dragStartRef.current.x;
          const dy = e.clientY - dragStartRef.current.y;
          if (Math.abs(dx) > 3 || Math.abs(dy) > 3) {
            dragStartRef.current.moved = true;
            userTransformedRef.current = true;
          }
          cameraRef.current = {
            ...cameraRef.current,
            originX: dragStartRef.current.ox + dx,
            originY: dragStartRef.current.oy + dy,
          };
          setRenderCount((c) => c + 1);
          return;
        }

        const cam = cameraRef.current;
        const wx = (sx - cam.originX) / cam.scale;
        const wy = (cam.originY - sy) / cam.scale;
        setCursorWorld([wx, wy]);

        if (sx > RULER_LEFT && sy < viewportSize.height - RULER_BOTTOM) {
          const hit = hitTestPlacements(wx, wy, prepared, invalidSetIds);
          setHoveredPiece((prev) => (prev?.index === hit?.index ? prev : hit));
        } else {
          setHoveredPiece(null);
        }
      },
      [invalidSetIds, prepared, viewportSize.height],
    );

    const handleMouseUp = useCallback(
      (e: React.MouseEvent<HTMLCanvasElement>) => {
        if (!isDraggingRef.current) return;
        isDraggingRef.current = false;
        if (!dragStartRef.current.moved) {
          const rect = e.currentTarget.getBoundingClientRect();
          const sx = e.clientX - rect.left;
          const sy = e.clientY - rect.top;
          if (sx > RULER_LEFT && sy < viewportSize.height - RULER_BOTTOM) {
            const cam = cameraRef.current;
            const wx = (sx - cam.originX) / cam.scale;
            const wy = (cam.originY - sy) / cam.scale;
            const hit = hitTestPlacements(wx, wy, prepared, invalidSetIds);
            setPinnedPiece(hit);
          }
        }
      },
      [invalidSetIds, prepared, viewportSize.height],
    );

    const handleMouseLeave = useCallback(() => {
      isDraggingRef.current = false;
      setCursorWorld(null);
      setHoveredPiece(null);
    }, []);

    // Minimap navigation click/drag
    const panFromMinimap = useCallback(
      (e: React.MouseEvent<HTMLCanvasElement>) => {
        userTransformedRef.current = true;
        const mc = minimapRef.current;
        if (!mc) return;
        const rect = mc.getBoundingClientRect();
        const px = e.clientX - rect.left;
        const py = e.clientY - rect.top;
        const mw = rect.width;
        const mh = rect.height;
        const pad = 6;
        const sc = Math.min((mw - pad * 2) / Math.max(1, L), (mh - pad * 2) / Math.max(1, W));
        const ox = (mw - L * sc) * 0.5;
        const oy = (mh - W * sc) * 0.5 + W * sc;

        const targetWx = (px - ox) / sc;
        const targetWy = (oy - py) / sc;
        const cam = cameraRef.current;
        const plotCenterX = RULER_LEFT + (viewportSize.width - RULER_LEFT) * 0.5;
        const plotCenterY = (viewportSize.height - RULER_BOTTOM) * 0.5;
        cameraRef.current = {
          ...cam,
          originX: plotCenterX - targetWx * cam.scale,
          originY: plotCenterY + targetWy * cam.scale,
        };
        setRenderCount((c) => c + 1);
      },
      [L, W, viewportSize],
    );

    const stepZoom = useCallback(
      (mult: number) => {
        userTransformedRef.current = true;
        const cam = cameraRef.current;
        const cx = RULER_LEFT + (viewportSize.width - RULER_LEFT) * 0.5;
        const cy = (viewportSize.height - RULER_BOTTOM) * 0.5;
        const wx = (cx - cam.originX) / cam.scale;
        const wy = (cam.originY - cy) / cam.scale;
        const next = Math.max(MIN_SCALE, Math.min(MAX_SCALE, cam.scale * mult));
        animateCameraTo({
          scale: next,
          originX: cx - wx * next,
          originY: cy + wy * next,
        }, 180);
      },
      [animateCameraTo, viewportSize],
    );

    const inspected = pinnedPiece ?? hoveredPiece;

    return (
      <div
        ref={containerRef}
        className="relative flex-1 w-full h-full overflow-hidden select-none"
        style={{ backgroundColor: 'var(--cad-canvas-bg)' }}
      >
        {/* Main HiDPI CAD Canvas */}
        <canvas
          ref={canvasRef}
          onWheel={handleWheel}
          onMouseDown={handleMouseDown}
          onMouseMove={handleMouseMove}
          onMouseUp={handleMouseUp}
          onMouseLeave={handleMouseLeave}
          className="block w-full h-full cursor-grab active:cursor-grabbing"
        />

        {/* Top-Left Floating CAD Toolbar */}
        <div
          className="absolute top-2.5 left-16 z-20 flex flex-wrap items-center gap-1.5 rounded-lg border border-slate-300 dark:border-[#1e2d42] bg-white/95 dark:bg-[#0e1522]/90 text-slate-800 dark:text-slate-100 px-2 py-1.5 shadow-lg backdrop-blur-md"
        >
          {/* Color Mode */}
          <div
            className="flex items-center rounded-md border p-0.5 text-[11px] font-medium"
            style={{ borderColor: 'var(--cad-border)' }}
            title="Coloring Mode"
          >
            <button
              type="button"
              onClick={() => onColorModeChange('set')}
              className={`flex items-center gap-1 rounded px-2 py-0.5 transition ${
                colorMode === 'set'
                  ? 'bg-cyan-500/20 text-cyan-700 dark:text-cyan-400 font-semibold'
                  : 'opacity-75 hover:opacity-100'
              }`}
            >
              <Layers className="w-3 h-3" />
              By Set
            </button>
            <button
              type="button"
              onClick={() => onColorModeChange('piece')}
              className={`rounded px-2 py-0.5 transition ${
                colorMode === 'piece'
                  ? 'bg-cyan-500/20 text-cyan-700 dark:text-cyan-400 font-semibold'
                  : 'opacity-75 hover:opacity-100'
              }`}
            >
              By Piece
            </button>
          </div>

          {/* Grid spacing */}
          <button
            type="button"
            onClick={() =>
              onGridSpacingChange(gridSpacing === 100 ? 500 : gridSpacing === 500 ? 0 : 100)
            }
            className={`flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium transition ${
              gridSpacing > 0
                ? 'border-cyan-500/50 bg-cyan-500/15 text-cyan-700 dark:text-cyan-400'
                : 'opacity-75 hover:opacity-100'
            }`}
            style={{ borderColor: gridSpacing > 0 ? undefined : 'var(--cad-border)' }}
            title="Cycle CAD Grid (100 mm / 500 mm / Off)"
          >
            <Grid3X3 className="w-3.5 h-3.5" />
            {gridSpacing === 0 ? 'Grid Off' : `${gridSpacing}mm`}
          </button>

          {/* 0.5 mm Safety Halo */}
          <button
            type="button"
            onClick={onToggleSafetyHalo}
            className={`flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium transition ${
              showSafetyHalo
                ? 'border-amber-500/50 bg-amber-500/20 text-amber-700 dark:text-amber-400'
                : 'opacity-80 hover:opacity-100'
            }`}
            style={{ borderColor: showSafetyHalo ? undefined : 'var(--cad-border)' }}
            title="Toggle 0.5 mm safety halo around each piece (tangent halos = exact 1.0 mm knife kerf)"
          >
            <ShieldCheck className="w-3.5 h-3.5" />
            0.5mm Halo
          </button>

          <div className="h-4 w-px mx-0.5" style={{ backgroundColor: 'var(--cad-border)' }} />

          {/* Zoom Controls */}
          <button
            type="button"
            onClick={() => stepZoom(1.45)}
            className="rounded-md border p-1 opacity-80 hover:opacity-100 transition"
            style={{ borderColor: 'var(--cad-border)' }}
            title="Zoom In"
          >
            <ZoomIn className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={() => stepZoom(1 / 1.45)}
            className="rounded-md border p-1 opacity-80 hover:opacity-100 transition"
            style={{ borderColor: 'var(--cad-border)' }}
            title="Zoom Out"
          >
            <ZoomOut className="w-3.5 h-3.5" />
          </button>
          <button
            type="button"
            onClick={fitToScreen}
            className="flex items-center gap-1 rounded-md border px-2 py-1 text-[11px] font-medium opacity-85 hover:opacity-100 transition"
            style={{ borderColor: 'var(--cad-border)' }}
            title="Fit Full Fabric Sheet to Screen"
          >
            <Maximize2 className="w-3.5 h-3.5" />
            Fit
          </button>

          {/* Zoom to Tightest Gap (Hero verification action!) */}
          <button
            type="button"
            disabled={!tightestGap}
            onClick={zoomToTightestGap}
            className={`flex items-center gap-1 rounded-md border px-2.5 py-1 text-[11px] font-semibold transition ${
              tightestGap
                ? 'border-amber-500/60 bg-amber-500/15 text-amber-700 dark:text-amber-400 hover:bg-amber-500/25'
                : 'opacity-40 cursor-not-allowed'
            }`}
            style={{ borderColor: tightestGap ? undefined : 'var(--cad-border)' }}
            title="Automatically zoom into the two closest pieces to inspect the 1.0 mm knife clearance"
          >
            <Crosshair className="w-3.5 h-3.5" />
            Tightest Gap
            {tightestGap && (
              <span className="font-mono-cad text-[10px] opacity-90">
                ({tightestGap.distance_mm.toFixed(3)}mm)
              </span>
            )}
          </button>

          {(isolatedSetId !== null || highlightedPieceId !== null) && (
            <button
              type="button"
              onClick={() => {
                onIsolateSet(null);
                onHighlightPiece(null);
              }}
              className="flex items-center gap-1 rounded-md border border-cyan-500/50 bg-cyan-500/15 px-2 py-1 text-[11px] font-medium text-cyan-400"
            >
              <X className="w-3 h-3" />
              Clear Filter
            </button>
          )}
        </div>

        {/* Piece & Clearance Inspector Floating HUD (Top-Right) */}
        {inspected && (
          <div
            className="absolute top-2.5 right-3 z-20 w-64 rounded-lg border p-3 text-xs shadow-xl backdrop-blur-md"
            style={{
              backgroundColor: isDark ? 'rgba(14, 21, 34, 0.94)' : 'rgba(255, 255, 255, 0.96)',
              borderColor: pinnedPiece ? '#06b6d4' : 'var(--cad-border)',
            }}
          >
            <div className="flex items-center justify-between gap-2 pb-1.5 mb-2 border-b" style={{ borderColor: 'var(--cad-border-subtle)' }}>
              <div className="flex items-center gap-1.5 min-w-0">
                <span
                  className="inline-block w-2.5 h-2.5 rounded-sm shrink-0"
                  style={{
                    backgroundColor:
                      colorMode === 'set'
                        ? getSetColor(inspected.setId)
                        : getPieceColor(inspected.pieceId, pieceOrderMap),
                  }}
                />
                <span className="font-semibold truncate">{inspected.pieceId}</span>
                <span className="font-mono-cad text-[10px] px-1.5 py-0.5 rounded bg-cyan-500/15 text-cyan-400">
                  Set #{inspected.setId}
                </span>
              </div>
              <div className="flex items-center gap-1">
                {pinnedPiece && (
                  <span title="Pinned (click canvas to unpin)">
                    <Pin className="w-3 h-3 text-cyan-400" />
                  </span>
                )}
                {pinnedPiece && (
                  <button
                    type="button"
                    onClick={() => setPinnedPiece(null)}
                    className="opacity-65 hover:opacity-100"
                  >
                    <X className="w-3.5 h-3.5" />
                  </button>
                )}
              </div>
            </div>

            <div className="grid grid-cols-2 gap-y-1.5 gap-x-2 text-[11px]">
              <span style={{ color: 'var(--cad-text-muted)' }}>Geometry</span>
              <span className="font-mono-cad text-right font-medium">
                {inspected.kind === 'circle'
                  ? `Circle R=${inspected.radius?.toFixed(1)}mm`
                  : `Poly ${inspected.vertexCount}v${inspected.isConcave ? ' (Concave)' : ''}`}
              </span>

              <span style={{ color: 'var(--cad-text-muted)' }}>Area</span>
              <span className="font-mono-cad text-right">{formatArea(inspected.area)} mm²</span>

              <span style={{ color: 'var(--cad-text-muted)' }}>Centroid</span>
              <span className="font-mono-cad text-right">
                ({inspected.centroid[0].toFixed(1)}, {inspected.centroid[1].toFixed(1)})
              </span>

              <span style={{ color: 'var(--cad-text-muted)' }}>BBox W×H</span>
              <span className="font-mono-cad text-right">
                {(inspected.bbox[2] - inspected.bbox[0]).toFixed(1)} ×{' '}
                {(inspected.bbox[3] - inspected.bbox[1]).toFixed(1)}
              </span>

              <span style={{ color: 'var(--cad-text-muted)' }}>Set Status</span>
              <span
                className={`font-mono-cad text-right font-semibold ${
                  inspected.isInvalidSet ? 'text-rose-400' : 'text-emerald-400'
                }`}
              >
                {inspected.isInvalidSet ? 'VIOLATION' : 'VALID'}
              </span>
            </div>

            <div className="flex items-center gap-1.5 mt-2.5 pt-2 border-t" style={{ borderColor: 'var(--cad-border-subtle)' }}>
              <button
                type="button"
                onClick={() =>
                  onIsolateSet(isolatedSetId === inspected.setId ? null : inspected.setId)
                }
                className="flex-1 rounded border px-2 py-1 text-[10px] font-medium hover:bg-cyan-500/15 hover:text-cyan-400 transition"
                style={{ borderColor: 'var(--cad-border)' }}
              >
                {isolatedSetId === inspected.setId ? 'Show All Sets' : `Isolate Set #${inspected.setId}`}
              </button>
              <button
                type="button"
                onClick={() =>
                  onHighlightPiece(
                    highlightedPieceId === inspected.pieceId ? null : inspected.pieceId,
                  )
                }
                className="flex-1 rounded border px-2 py-1 text-[10px] font-medium hover:bg-cyan-500/15 hover:text-cyan-400 transition"
                style={{ borderColor: 'var(--cad-border)' }}
              >
                {highlightedPieceId === inspected.pieceId ? 'Clear Type' : `All ${inspected.pieceId}`}
              </button>
            </div>
          </div>
        )}

        {/* Bottom-Left Live Coordinate & Zoom Telemetry Pill */}
        <div className="absolute bottom-9 left-16 z-20 flex items-center gap-3 rounded-md border border-slate-300 dark:border-[#1e2d42] bg-white/95 dark:bg-[#0e1522]/90 text-slate-800 dark:text-slate-100 px-2.5 py-1 text-[11px] font-mono-cad backdrop-blur-md">
          <span>
            <span className="text-emerald-400 font-semibold">X</span>{' '}
            {cursorWorld ? formatMm(cursorWorld[0]) : '—'} mm
          </span>
          <span>
            <span className="text-amber-400 font-semibold">Y</span>{' '}
            {cursorWorld ? formatMm(cursorWorld[1]) : '—'} mm
          </span>
          <span className="opacity-40">|</span>
          <span>{zoomScale.toFixed(zoomScale >= 10 ? 1 : 2)} px/mm</span>
          <span className="opacity-40">|</span>
          <span>{prepared.length} pcs</span>
          {zoomScale >= 14 && (
            <span className="px-1.5 py-0.2 rounded bg-cyan-500/20 text-cyan-400 text-[10px]">
              1mm Micro-Grid Active
            </span>
          )}
        </div>

        {/* Bottom-Right Interactive Minimap (BUG-16: lifted above the coordinate pill when the
            viewport is too narrow for both side by side: 64 px ruler + ~290 px pill + ~215 px map) */}
        <div
          className="absolute right-3 z-20 rounded-lg border shadow-lg overflow-hidden backdrop-blur-md"
          style={{
            bottom: viewportSize.width < 640 ? 72 : 36,
            backgroundColor: isDark ? 'rgba(11, 18, 32, 0.92)' : 'rgba(255, 255, 255, 0.94)',
            borderColor: 'var(--cad-border)',
          }}
        >
          <div
            className="flex items-center justify-between px-2 py-1 text-[10px] font-medium border-b"
            style={{ borderColor: 'var(--cad-border-subtle)', color: 'var(--cad-text-muted)' }}
          >
            <span className="font-mono-cad">
              ROLL {L}×{W} mm
            </span>
            <button
              type="button"
              onClick={() => setShowMinimap((v) => !v)}
              className="hover:text-cyan-400 transition"
              title="Toggle Minimap"
            >
              <Eye className="w-3 h-3" />
            </button>
          </div>
          {showMinimap && (
            <canvas
              ref={minimapRef}
              onMouseDown={(e) => {
                minimapDragRef.current = true;
                panFromMinimap(e);
              }}
              onMouseMove={(e) => {
                if (minimapDragRef.current) panFromMinimap(e);
              }}
              onMouseUp={() => {
                minimapDragRef.current = false;
              }}
              onMouseLeave={() => {
                minimapDragRef.current = false;
              }}
              className="block cursor-pointer"
            />
          )}
        </div>
      </div>
    );
  },
);
