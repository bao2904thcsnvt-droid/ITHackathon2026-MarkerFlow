import React from 'react';
import { Circle, Pentagon } from 'lucide-react';
import type { InputSummary, PieceSummary } from '../types';
import { CAD_PALETTE, formatArea } from '../utils/cadMath';

interface PieceGalleryProps {
  summary: InputSummary | null;
  highlightedPieceId: string | null;
  onHighlightPiece: (pieceId: string | null) => void;
}

const PieceThumb: React.FC<{ piece: PieceSummary; color: string }> = ({ piece, color }) => {
  if (piece.kind === 'circle') {
    return (
      <svg viewBox="0 0 64 44" className="w-full h-11">
        <circle
          cx="32"
          cy="22"
          r="16"
          fill={color}
          fillOpacity="0.24"
          stroke={color}
          strokeWidth="1.8"
        />
        <line x1="32" y1="22" x2="48" y2="22" stroke={color} strokeWidth="1" strokeDasharray="2 2" />
      </svg>
    );
  }

  const verts = piece.vertices ?? [];
  if (verts.length < 3) return null;

  let xmin = Infinity;
  let ymin = Infinity;
  let xmax = -Infinity;
  let ymax = -Infinity;
  for (const [x, y] of verts) {
    if (x < xmin) xmin = x;
    if (y < ymin) ymin = y;
    if (x > xmax) xmax = x;
    if (y > ymax) ymax = y;
  }
  const pw = Math.max(1e-3, xmax - xmin);
  const ph = Math.max(1e-3, ymax - ymin);
  const vw = 64;
  const vh = 44;
  const pad = 5;
  const sc = Math.min((vw - pad * 2) / pw, (vh - pad * 2) / ph);
  const ox = (vw - pw * sc) * 0.5;
  const oy = (vh - ph * sc) * 0.5;

  // Preserve Y-up orientation (ymax at top, ymin at bottom)
  const pts = verts
    .map(([x, y]) => `${(ox + (x - xmin) * sc).toFixed(1)},${(oy + (ymax - y) * sc).toFixed(1)}`)
    .join(' ');

  return (
    <svg viewBox="0 0 64 44" className="w-full h-11">
      <polygon
        points={pts}
        fill={color}
        fillOpacity="0.24"
        stroke={color}
        strokeWidth="1.6"
        strokeLinejoin="round"
      />
    </svg>
  );
};

export const PieceGallery: React.FC<PieceGalleryProps> = ({
  summary,
  highlightedPieceId,
  onHighlightPiece,
}) => {
  if (!summary) {
    return (
      <div className="text-xs py-6 text-center" style={{ color: 'var(--cad-text-muted)' }}>
        Select a sample or drop an Input JSON to inspect pattern pieces.
      </div>
    );
  }

  return (
    <div className="space-y-2.5">
      {/* Compact Set Summary Metrics */}
      <div
        className="grid grid-cols-3 gap-1.5 rounded-lg border p-2 text-center"
        style={{
          backgroundColor: 'var(--cad-panel-alt)',
          borderColor: 'var(--cad-border-subtle)',
        }}
      >
        <div>
          <div className="text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
            Pieces / Set
          </div>
          <div className="font-mono-cad text-xs font-semibold mt-0.5">
            {summary.total_pieces_per_set}{' '}
            <span className="text-[10px] opacity-65">({summary.piece_types}t)</span>
          </div>
        </div>
        <div>
          <div className="text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
            A_set (mm²)
          </div>
          <div className="font-mono-cad text-xs font-semibold mt-0.5">
            {formatArea(summary.set_area)}
          </div>
        </div>
        <div>
          <div className="text-[10px] uppercase tracking-wider" style={{ color: 'var(--cad-text-muted)' }}>
            Upper n_max
          </div>
          <div className="font-mono-cad text-xs font-bold text-cyan-700 dark:text-cyan-400 mt-0.5">
            {summary.n_max} sets
          </div>
        </div>
      </div>

      {/* Piece Thumbnail Cards */}
      <div className="grid grid-cols-2 gap-1.5 max-h-60 overflow-y-auto pr-0.5">
        {summary.pieces.map((piece, idx) => {
          const color = CAD_PALETTE[idx % CAD_PALETTE.length];
          const isSelected = highlightedPieceId === piece.id;
          return (
            <button
              key={piece.id}
              type="button"
              onClick={() => onHighlightPiece(isSelected ? null : piece.id)}
              className={`group text-left rounded-lg border p-1.5 transition ${
                isSelected
                  ? 'border-cyan-500 bg-cyan-500/15 ring-1 ring-cyan-500/40'
                  : 'hover:border-cyan-500/50'
              }`}
              style={{
                backgroundColor: isSelected ? undefined : 'var(--cad-panel-alt)',
                borderColor: isSelected ? undefined : 'var(--cad-border-subtle)',
              }}
              title="Click to highlight all instances of this piece on canvas"
            >
              <div className="flex items-center justify-between gap-1 mb-0.5">
                <span className="text-[11px] font-semibold truncate">{piece.id}</span>
                <span className="font-mono-cad text-[10px] px-1 py-0.2 rounded bg-slate-500/20 font-semibold shrink-0">
                  ×{piece.quantity}
                </span>
              </div>
              <PieceThumb piece={piece} color={color} />
              <div
                className="flex items-center justify-between text-[9.5px] font-mono-cad mt-0.5"
                style={{ color: 'var(--cad-text-muted)' }}
              >
                <span className="flex items-center gap-0.5 truncate">
                  {piece.kind === 'circle' ? (
                    <>
                      <Circle className="w-2.5 h-2.5 text-cyan-400 shrink-0" />
                      R{piece.radius?.toFixed(0)}
                    </>
                  ) : (
                    <>
                      <Pentagon className="w-2.5 h-2.5 shrink-0" />
                      {piece.vertex_count}v{piece.is_concave ? '·C' : ''}
                    </>
                  )}
                </span>
                <span>{Math.round(piece.area / 100) / 10}k</span>
              </div>
            </button>
          );
        })}
      </div>
    </div>
  );
};
