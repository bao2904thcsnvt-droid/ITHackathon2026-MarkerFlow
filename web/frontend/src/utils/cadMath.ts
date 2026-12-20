import type { InputPiece, InspectedPlacement, MarkerInput, Placement } from '../types';

/** High-contrast precision CAD palette (distinct on both dark obsidian and light blueprint sheets) */
export const CAD_PALETTE = [
  '#06b6d4', // cyan
  '#3b82f6', // cobalt
  '#10b981', // emerald
  '#f59e0b', // amber
  '#8b5cf6', // violet
  '#ec4899', // magenta
  '#14b8a6', // teal
  '#f97316', // orange
  '#6366f1', // indigo
  '#84cc16', // lime
  '#0ea5e9', // sky
  '#e11d48', // rose
  '#a855f7', // purple
  '#22c55e', // green
  '#eab308', // yellow
  '#2563eb', // blue
];

export function getSetColor(setId: number): string {
  const idx = Math.abs(setId - 1) % CAD_PALETTE.length;
  return CAD_PALETTE[idx];
}

export function getPieceColor(pieceId: string, pieceOrderMap: Map<string, number>): string {
  const idx = pieceOrderMap.get(pieceId) ?? 0;
  return CAD_PALETTE[idx % CAD_PALETTE.length];
}

export function hexToRgba(hex: string, alpha: number): string {
  const clean = hex.replace('#', '');
  const r = parseInt(clean.slice(0, 2), 16);
  const g = parseInt(clean.slice(2, 4), 16);
  const b = parseInt(clean.slice(4, 6), 16);
  return `rgba(${r}, ${g}, ${b}, ${alpha})`;
}

export interface PreparedPlacement {
  index: number;
  setId: number;
  pieceId: string;
  kind: 'circle' | 'polygon';
  radius: number;
  center: [number, number];
  vertices?: [number, number][];
  bbox: [number, number, number, number]; // [xmin, ymin, xmax, ymax] in world mm (Y-up)
  area: number;
  isConcave: boolean;
}

export function computePolygonArea(verts: [number, number][]): number {
  let sum = 0;
  const n = verts.length;
  for (let i = 0; i < n; i++) {
    const [x1, y1] = verts[i];
    const [x2, y2] = verts[(i + 1) % n];
    sum += x1 * y2 - x2 * y1;
  }
  return Math.abs(sum) * 0.5;
}

export function computePolygonCentroid(verts: [number, number][]): [number, number] {
  const n = verts.length;
  if (n === 0) return [0, 0];
  let signedA = 0;
  let cx = 0;
  let cy = 0;
  for (let i = 0; i < n; i++) {
    const [x1, y1] = verts[i];
    const [x2, y2] = verts[(i + 1) % n];
    const cross = x1 * y2 - x2 * y1;
    signedA += cross;
    cx += (x1 + x2) * cross;
    cy += (y1 + y2) * cross;
  }
  signedA *= 0.5;
  if (Math.abs(signedA) < 1e-8) {
    let sx = 0;
    let sy = 0;
    for (const [x, y] of verts) {
      sx += x;
      sy += y;
    }
    return [sx / n, sy / n];
  }
  return [cx / (6 * signedA), cy / (6 * signedA)];
}

export function computePolygonIsConcave(verts: [number, number][]): boolean {
  const n = verts.length;
  if (n < 4) return false;
  let hasPos = false;
  let hasNeg = false;
  for (let i = 0; i < n; i++) {
    const p0 = verts[(i - 1 + n) % n];
    const p1 = verts[i];
    const p2 = verts[(i + 1) % n];
    const cross = (p1[0] - p0[0]) * (p2[1] - p1[1]) - (p1[1] - p0[1]) * (p2[0] - p1[0]);
    if (cross > 1e-6) hasPos = true;
    else if (cross < -1e-6) hasNeg = true;
    if (hasPos && hasNeg) return true;
  }
  return false;
}

export function preparePlacements(
  input: MarkerInput | null,
  placements: Placement[],
): PreparedPlacement[] {
  const specMap = new Map<string, InputPiece>();
  if (input) {
    for (const p of input.pieces) {
      specMap.set(p.id, p);
    }
  }

  const out: PreparedPlacement[] = [];
  for (let i = 0; i < placements.length; i++) {
    const pl = placements[i];
    const spec = specMap.get(pl.piece_id);
    if (spec && typeof spec.radius === 'number' && pl.center) {
      const [cx, cy] = pl.center;
      const r = spec.radius;
      out.push({
        index: i,
        setId: pl.set_id,
        pieceId: pl.piece_id,
        kind: 'circle',
        radius: r,
        center: [cx, cy],
        bbox: [cx - r, cy - r, cx + r, cy + r],
        area: Math.PI * r * r,
        isConcave: false,
      });
    } else if (pl.vertices && pl.vertices.length >= 3) {
      let xmin = Infinity;
      let ymin = Infinity;
      let xmax = -Infinity;
      let ymax = -Infinity;
      for (const [vx, vy] of pl.vertices) {
        if (vx < xmin) xmin = vx;
        if (vy < ymin) ymin = vy;
        if (vx > xmax) xmax = vx;
        if (vy > ymax) ymax = vy;
      }
      out.push({
        index: i,
        setId: pl.set_id,
        pieceId: pl.piece_id,
        kind: 'polygon',
        radius: 0,
        center: computePolygonCentroid(pl.vertices),
        vertices: pl.vertices,
        bbox: [xmin, ymin, xmax, ymax],
        area: computePolygonArea(pl.vertices),
        isConcave: computePolygonIsConcave(pl.vertices),
      });
    }
  }
  return out;
}

export function pointInPolygon2D(px: number, py: number, verts: [number, number][]): boolean {
  let inside = false;
  const n = verts.length;
  for (let i = 0, j = n - 1; i < n; j = i++) {
    const xi = verts[i][0];
    const yi = verts[i][1];
    const xj = verts[j][0];
    const yj = verts[j][1];
    const intersect = (yi > py) !== (yj > py) && px < ((xj - xi) * (py - yi)) / (yj - yi) + xi;
    if (intersect) inside = !inside;
  }
  return inside;
}

export function hitTestPlacements(
  wx: number,
  wy: number,
  prepared: PreparedPlacement[],
  invalidSetIds: Set<number>,
): InspectedPlacement | null {
  // Search reverse order (topmost drawn first)
  for (let i = prepared.length - 1; i >= 0; i--) {
    const p = prepared[i];
    const [x0, y0, x1, y1] = p.bbox;
    if (wx < x0 || wx > x1 || wy < y0 || wy > y1) continue;
    if (p.kind === 'circle') {
      const dx = wx - p.center[0];
      const dy = wy - p.center[1];
      if (dx * dx + dy * dy <= p.radius * p.radius) {
        return {
          index: p.index,
          setId: p.setId,
          pieceId: p.pieceId,
          kind: 'circle',
          vertexCount: 0,
          radius: p.radius,
          area: p.area,
          centroid: p.center,
          bbox: p.bbox,
          isConcave: false,
          isInvalidSet: invalidSetIds.has(p.setId),
        };
      }
    } else if (p.vertices && pointInPolygon2D(wx, wy, p.vertices)) {
      return {
        index: p.index,
        setId: p.setId,
        pieceId: p.pieceId,
        kind: 'polygon',
        vertexCount: p.vertices.length,
        radius: null,
        area: p.area,
        centroid: p.center,
        bbox: p.bbox,
        isConcave: p.isConcave,
        isInvalidSet: invalidSetIds.has(p.setId),
      };
    }
  }
  return null;
}

/** Choose clean CAD ruler tick intervals (0.5, 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000 mm) */
export function chooseRulerStep(pxPerMm: number): { major: number; minor: number } {
  const targetMajorPx = 95;
  const rawMm = targetMajorPx / Math.max(pxPerMm, 1e-6);
  const candidates = [0.2, 0.5, 1, 2, 5, 10, 20, 50, 100, 200, 250, 500, 1000, 2000];
  let major = candidates[candidates.length - 1];
  for (const c of candidates) {
    if (c >= rawMm) {
      major = c;
      break;
    }
  }
  const minor = major >= 100 ? major / 5 : major >= 10 ? major / 5 : major / 2;
  return { major, minor };
}

export function formatMm(v: number): string {
  if (Math.abs(v) >= 100) return v.toFixed(1);
  if (Math.abs(v) >= 10) return v.toFixed(2);
  return v.toFixed(3);
}

export function formatArea(v: number): string {
  return Math.round(v).toLocaleString('en-US');
}

/** Error position on the sheet, or null for sheet-level errors that carry `location: null`. */
export function errorPoint(err: { location?: [number, number] | null }): [number, number] | null {
  const loc = err.location;
  if (!Array.isArray(loc) || loc.length < 2) return null;
  const [x, y] = loc;
  return Number.isFinite(x) && Number.isFinite(y) ? [x, y] : null;
}
