"""
Fallback Python Demo Solver for MarkerFlow Studio.
Implements the EXACT CLI Contract of the C++20 Native Solver:
  solver --input <in.json> --output <out.json> --time-limit <sec>
         --threads <N> --seed <S> --strategy <auto|fast|block|gls>
         --progress-jsonl <progress.jsonl>

Algorithm:
  - Fast AABB-free Bottom-Left placement + exact binary-search slide-left/slide-down
  - Exact rigid-cluster interlocking pitch search (1-set tiling & 180-deg 2-set dipole tiling)
  - Tail-space residual packing + multi-start GLS refinement
Produces 100% VALID marker layouts (exact >= 1.0 mm clearance, zero overlap,
no flipping, strictly inside [0, L] x [0, W]) with real-time incremental streaming.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import random
import signal
import sys
import time
from collections import defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

import numpy as np

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
    from web.backend.geometry import (
        aabb_distance,
        circle_area,
        circle_bbox,
        circle_circle_distance,
        circle_polygon_distance,
        compute_obb_angle,
        is_circle_piece,
        polygon_area,
        polygon_bbox,
        polygon_polygon_distance,
        rotate_translate_vertices,
    )
else:
    from .geometry import (
        aabb_distance,
        circle_area,
        circle_bbox,
        circle_circle_distance,
        circle_polygon_distance,
        compute_obb_angle,
        is_circle_piece,
        polygon_area,
        polygon_bbox,
        polygon_polygon_distance,
        rotate_translate_vertices,
    )


SAFE_GAP = 1.04  # Target >= 1.04 mm (strictly satisfies >= 1.0 mm with numeric headroom)
CELL_SIZE = 160.0

_STOP_REQUESTED = False


def _handle_sigterm(signum: int, frame: Any) -> None:
    global _STOP_REQUESTED
    _STOP_REQUESTED = True


@dataclass
class _PieceVariant:
    piece_id: str
    is_circle: bool
    area: float
    angle_rad: float
    width: float
    height: float
    radius: float = 0.0
    local_verts: Optional[np.ndarray] = None  # shifted so min_x=0, min_y=0


@dataclass
class _PlacedItem:
    set_id: int
    piece_id: str
    is_circle: bool
    bbox: Tuple[float, float, float, float]
    center: Tuple[float, float]
    radius: float = 0.0
    vertices: Optional[np.ndarray] = None


def _shift_item(it: _PlacedItem, dx: float, dy: float, new_set_id: int) -> _PlacedItem:
    b = (it.bbox[0] + dx, it.bbox[1] + dy, it.bbox[2] + dx, it.bbox[3] + dy)
    c = (it.center[0] + dx, it.center[1] + dy)
    if it.is_circle:
        return _PlacedItem(
            set_id=new_set_id,
            piece_id=it.piece_id,
            is_circle=True,
            bbox=b,
            center=c,
            radius=it.radius,
        )
    assert it.vertices is not None
    return _PlacedItem(
        set_id=new_set_id,
        piece_id=it.piece_id,
        is_circle=False,
        bbox=b,
        center=c,
        vertices=it.vertices + np.array([dx, dy], dtype=np.float64),
    )


def _rotate180_cluster(items: List[_PlacedItem], L_box: float, W: float, new_set_id: int) -> List[_PlacedItem]:
    """Proper 180-degree rotation (NO flip! det(R)=+1) inside [0, L_box] x [0, W]."""
    out: List[_PlacedItem] = []
    for it in items:
        if it.is_circle:
            nc = (L_box - it.center[0], W - it.center[1])
            out.append(_PlacedItem(
                set_id=new_set_id,
                piece_id=it.piece_id,
                is_circle=True,
                bbox=circle_bbox(nc, it.radius),
                center=nc,
                radius=it.radius,
            ))
        else:
            assert it.vertices is not None
            nv = np.empty_like(it.vertices)
            nv[:, 0] = L_box - it.vertices[:, 0]
            nv[:, 1] = W - it.vertices[:, 1]
            nb = polygon_bbox(nv)
            out.append(_PlacedItem(
                set_id=new_set_id,
                piece_id=it.piece_id,
                is_circle=False,
                bbox=nb,
                center=(L_box - it.center[0], W - it.center[1]),
                vertices=nv,
            ))
    # Normalize min_x to 0 and keep y within [0, W]
    min_x = min(it.bbox[0] for it in out)
    min_y = min(it.bbox[1] for it in out)
    max_y = max(it.bbox[3] for it in out)
    dy = -min_y if min_y < 0.0 else (W - max_y if max_y > W else 0.0)
    if abs(min_x) > 1e-9 or abs(dy) > 1e-9:
        out = [_shift_item(it, -min_x, dy, new_set_id) for it in out]
    return out


class _SpatialBoard:
    """Spatial hash grid supporting ultra-fast AABB check + exact clearance check."""

    def __init__(self, L: float, W: float, gap: float = SAFE_GAP) -> None:
        self.L = L
        self.W = W
        self.gap = gap
        self.items: List[_PlacedItem] = []
        self.grid: Dict[Tuple[int, int], List[int]] = defaultdict(list)

    def _cells(self, bbox: Tuple[float, float, float, float], pad: float = 0.0) -> Tuple[int, int, int, int]:
        x0 = int(math.floor((bbox[0] - pad) / CELL_SIZE))
        y0 = int(math.floor((bbox[1] - pad) / CELL_SIZE))
        x1 = int(math.floor((bbox[2] + pad) / CELL_SIZE))
        y1 = int(math.floor((bbox[3] + pad) / CELL_SIZE))
        return (x0, y0, x1, y1)

    def add(self, item: _PlacedItem) -> int:
        idx = len(self.items)
        self.items.append(item)
        x0, y0, x1, y1 = self._cells(item.bbox)
        for cx in range(x0, x1 + 1):
            for cy in range(y0, y1 + 1):
                self.grid[(cx, cy)].append(idx)
        return idx

    def rollback_to(self, count: int) -> None:
        while len(self.items) > count:
            idx = len(self.items) - 1
            item = self.items.pop()
            x0, y0, x1, y1 = self._cells(item.bbox)
            for cx in range(x0, x1 + 1):
                for cy in range(y0, y1 + 1):
                    bucket = self.grid.get((cx, cy))
                    if bucket and bucket[-1] == idx:
                        bucket.pop()
                    elif bucket and idx in bucket:
                        bucket.remove(idx)

    def max_x(self) -> float:
        return max((it.bbox[2] for it in self.items), default=0.0)

    def _neighbors(self, bbox: Tuple[float, float, float, float]) -> List[int]:
        x0, y0, x1, y1 = self._cells(bbox, pad=self.gap + 0.05)
        seen = set()
        out: List[int] = []
        for cx in range(x0, x1 + 1):
            for cy in range(y0, y1 + 1):
                for idx in self.grid.get((cx, cy), ()):
                    if idx not in seen:
                        seen.add(idx)
                        out.append(idx)
        return out

    def fits_aabb_fast(self, var: _PieceVariant, x: float, y: float) -> bool:
        """Microsecond AABB-disjoint check (sufficient condition for exact validity)."""
        if x < 0.0 or y < 0.0 or x + var.width > self.L or y + var.height > self.W:
            return False
        bbox = (x, y, x + var.width, y + var.height)
        for idx in self._neighbors(bbox):
            if aabb_distance(bbox, self.items[idx].bbox) < self.gap:
                return False
        return True

    def fits_item_exact(self, cand: _PlacedItem) -> bool:
        bx0, by0, bx1, by1 = cand.bbox
        if bx0 < 0.0 or by0 < 0.0 or bx1 > self.L or by1 > self.W:
            return False
        for idx in self._neighbors(cand.bbox):
            other = self.items[idx]
            if aabb_distance(cand.bbox, other.bbox) >= self.gap:
                continue
            if cand.is_circle and other.is_circle:
                d, _, _ = circle_circle_distance(cand.center, cand.radius, other.center, other.radius)
            elif cand.is_circle and not other.is_circle:
                assert other.vertices is not None
                d, _, _ = circle_polygon_distance(cand.center, cand.radius, other.vertices)
            elif not cand.is_circle and other.is_circle:
                assert cand.vertices is not None
                d, _, _ = circle_polygon_distance(other.center, other.radius, cand.vertices)
            else:
                assert cand.vertices is not None and other.vertices is not None
                d, _, _ = polygon_polygon_distance(cand.vertices, other.vertices)
            if d < self.gap:
                return False
        return True

    def fits_exact(self, var: _PieceVariant, x: float, y: float) -> bool:
        if x < 0.0 or y < 0.0 or x + var.width > self.L or y + var.height > self.W:
            return False
        bbox = (x, y, x + var.width, y + var.height)
        nbs = self._neighbors(bbox)
        if not nbs:
            return True

        if var.is_circle:
            c = (x + var.radius, y + var.radius)
            r = var.radius
            for idx in nbs:
                other = self.items[idx]
                if aabb_distance(bbox, other.bbox) >= self.gap:
                    continue
                if other.is_circle:
                    d, _, _ = circle_circle_distance(c, r, other.center, other.radius)
                else:
                    assert other.vertices is not None
                    d, _, _ = circle_polygon_distance(c, r, other.vertices)
                if d < self.gap:
                    return False
            return True

        assert var.local_verts is not None
        verts: Optional[np.ndarray] = None
        for idx in nbs:
            other = self.items[idx]
            if aabb_distance(bbox, other.bbox) >= self.gap:
                continue
            if verts is None:
                verts = var.local_verts + np.array([x, y], dtype=np.float64)
            if other.is_circle:
                d, _, _ = circle_polygon_distance(other.center, other.radius, verts)
            else:
                assert other.vertices is not None
                d, _, _ = polygon_polygon_distance(verts, other.vertices)
            if d < self.gap:
                return False
        return True

    def fits_cluster_exact(self, cluster: List[_PlacedItem], dx: float, dy: float = 0.0) -> bool:
        for it in cluster:
            shifted = _shift_item(it, dx, dy, it.set_id)
            if not self.fits_item_exact(shifted):
                return False
        return True

    def make_item(self, set_id: int, var: _PieceVariant, x: float, y: float) -> _PlacedItem:
        bbox = (x, y, x + var.width, y + var.height)
        if var.is_circle:
            return _PlacedItem(
                set_id=set_id,
                piece_id=var.piece_id,
                is_circle=True,
                bbox=bbox,
                center=(x + var.radius, y + var.radius),
                radius=var.radius,
            )
        assert var.local_verts is not None
        verts = var.local_verts + np.array([x, y], dtype=np.float64)
        return _PlacedItem(
            set_id=set_id,
            piece_id=var.piece_id,
            is_circle=False,
            bbox=bbox,
            center=(x + 0.5 * var.width, y + 0.5 * var.height),
            vertices=verts,
        )

    def slide_compact(self, var: _PieceVariant, x: float, y: float, passes: int = 1) -> Tuple[float, float]:
        """Exact binary-search slide left (-x) and down (-y) into curved cavities."""
        cx, cy = x, y
        for _ in range(passes):
            # Slide left
            if cx > 0.3:
                step = min(cx, max(var.width * 0.4, 30.0))
                best_x = cx
                probe = max(0.0, best_x - step)
                while probe < best_x - 0.15 and self.fits_exact(var, probe, cy):
                    best_x = probe
                    if best_x <= 0.0:
                        break
                    step = min(best_x, step * 1.8)
                    probe = max(0.0, best_x - step)
                if best_x > 0.0:
                    lo, hi = probe, best_x
                    for _ in range(6):
                        mid = 0.5 * (lo + hi)
                        if self.fits_exact(var, mid, cy):
                            hi = mid
                        else:
                            lo = mid
                    cx = hi
                else:
                    cx = 0.0

            # Slide down
            if cy > 0.3:
                step = min(cy, max(var.height * 0.4, 30.0))
                best_y = cy
                probe = max(0.0, best_y - step)
                while probe < best_y - 0.15 and self.fits_exact(var, cx, probe):
                    best_y = probe
                    if best_y <= 0.0:
                        break
                    step = min(best_y, step * 1.8)
                    probe = max(0.0, best_y - step)
                if best_y > 0.0:
                    lo, hi = probe, best_y
                    for _ in range(6):
                        mid = 0.5 * (lo + hi)
                        if self.fits_exact(var, cx, mid):
                            hi = mid
                        else:
                            lo = mid
                    cy = hi
                else:
                    cy = 0.0
        return (cx, cy)

    def to_placements(self) -> List[Dict[str, Any]]:
        out: List[Dict[str, Any]] = []
        for it in self.items:
            if it.is_circle:
                out.append({
                    "set_id": it.set_id,
                    "piece_id": it.piece_id,
                    "center": [round(float(it.center[0]), 10), round(float(it.center[1]), 10)],
                })
            else:
                assert it.vertices is not None
                out.append({
                    "set_id": it.set_id,
                    "piece_id": it.piece_id,
                    "vertices": [
                        [round(float(vx), 10), round(float(vy), 10)]
                        for vx, vy in it.vertices
                    ],
                })
        return out


def _build_piece_variants(
    pieces: List[Dict[str, Any]],
    angle_mode: str = "standard",
) -> Tuple[List[Tuple[str, float, List[_PieceVariant]]], float]:
    set_items: List[Tuple[str, float, List[_PieceVariant]]] = []
    set_area = 0.0

    for p in pieces:
        pid = str(p["id"])
        qty = int(p.get("quantity", 1))
        if is_circle_piece(p):
            r = float(p["radius"])
            area = circle_area(r)
            set_area += area * qty
            var = _PieceVariant(
                piece_id=pid,
                is_circle=True,
                area=area,
                angle_rad=0.0,
                width=2.0 * r,
                height=2.0 * r,
                radius=r,
            )
            for _ in range(qty):
                set_items.append((pid, area, [var]))
        else:
            raw_verts = np.asarray(p["vertices"], dtype=np.float64)
            area = polygon_area(raw_verts)
            set_area += area * qty
            obb = compute_obb_angle(raw_verts)
            if angle_mode == "fast":
                angles = [obb, obb + 0.5 * math.pi, obb + math.pi, obb + 1.5 * math.pi]
            elif angle_mode == "rich":
                angles = [obb + k * (math.pi / 6.0) for k in range(12)] + [0.0, 0.5 * math.pi]
            else:
                angles = [
                    obb,
                    obb + math.pi,
                    obb + 0.5 * math.pi,
                    obb + 1.5 * math.pi,
                    0.0,
                    0.5 * math.pi,
                ]

            uniq_angles: List[float] = []
            for a in angles:
                a_norm = a % (2.0 * math.pi)
                if all(abs(((a_norm - u + math.pi) % (2.0 * math.pi)) - math.pi) > 0.08 for u in uniq_angles):
                    uniq_angles.append(a_norm)

            variants: List[_PieceVariant] = []
            for a in uniq_angles:
                rot = rotate_translate_vertices(raw_verts, a)
                xmin, ymin, xmax, ymax = polygon_bbox(rot)
                local = rot - np.array([xmin, ymin], dtype=np.float64)
                variants.append(_PieceVariant(
                    piece_id=pid,
                    is_circle=False,
                    area=area,
                    angle_rad=a,
                    width=float(xmax - xmin),
                    height=float(ymax - ymin),
                    local_verts=local,
                ))
            # Sort variants preferring compact width (tight strip along L)
            variants.sort(key=lambda v: v.width * v.height)
            for _ in range(qty):
                set_items.append((pid, area, variants))

    return (set_items, set_area)


def _generate_fast_anchors(
    board: _SpatialBoard,
    var: _PieceVariant,
) -> List[Tuple[float, float]]:
    """Fast Bottom-Left candidate anchors (for microsecond AABB screening)."""
    L, W = board.L, board.W
    gap = board.gap + 0.05
    anchors: List[Tuple[float, float]] = [(0.0, 0.0)]

    items = board.items
    sample = items[-100:] if len(items) > 100 else items

    for it in sample:
        bx0, by0, bx1, by1 = it.bbox
        rx = bx1 + gap
        if rx + var.width <= L:
            anchors.append((rx, 0.0))
            if by0 + var.height <= W:
                anchors.append((rx, by0))
            if by1 - var.height >= 0.0:
                anchors.append((rx, by1 - var.height))
        ty = by1 + gap
        if ty + var.height <= W:
            if bx0 + var.width <= L:
                anchors.append((bx0, ty))
            if bx1 - var.width >= 0.0 and bx1 <= L:
                anchors.append((bx1 - var.width, ty))
        by_down = by0 - gap - var.height
        if by_down >= 0.0 and bx0 + var.width <= L:
            anchors.append((bx0, by_down))

    seen = set()
    uniq: List[Tuple[float, float]] = []
    for ax, ay in anchors:
        if ax < 0.0 or ay < 0.0 or ax + var.width > L or ay + var.height > W:
            continue
        key = (int(ax * 0.5), int(ay * 0.5))
        if key not in seen:
            seen.add(key)
            uniq.append((ax, ay))

    uniq.sort(key=lambda pt: (pt[0] + var.width, pt[1]))
    return uniq


def _place_one_piece_fast(
    board: _SpatialBoard,
    set_id: int,
    variants: List[_PieceVariant],
    slide_passes: int = 1,
    rng: Optional[random.Random] = None,
    max_variants: int = 3,
) -> bool:
    """
    Ultra-fast placement:
      1. Find earliest AABB-disjoint Bottom-Left anchor (microseconds, zero NumPy calls)
      2. Pull left & down via exact polygon/circle slide_compact into curved cavities!
    """
    best_score = float("inf")
    best_choice: Optional[Tuple[_PieceVariant, float, float]] = None

    ordered_vars = list(variants)
    if rng is not None and len(ordered_vars) > 1:
        # Keep top variants prioritized with occasional exploration
        if rng.random() < 0.65:
            rng.shuffle(ordered_vars)

    for var in ordered_vars[:max_variants]:
        if var.width > board.L or var.height > board.W:
            continue

        anchors = _generate_fast_anchors(board, var)
        found: Optional[Tuple[float, float]] = None

        # Phase 1: Microsecond AABB-free search
        for ax, ay in anchors:
            if ax + var.width > best_score + 260.0:
                break
            if board.fits_aabb_fast(var, ax, ay):
                found = (ax, ay)
                break

        # Phase 2: If AABB-free didn't fit (e.g. near right end of roll), try a few exact cavity anchors
        if found is None:
            for ax, ay in anchors[:16]:
                if ax + var.width > best_score + 260.0:
                    break
                if board.fits_exact(var, ax, ay):
                    found = (ax, ay)
                    break

        if found is not None:
            sx, sy = board.slide_compact(var, found[0], found[1], passes=slide_passes)
            score = sx + var.width + 0.03 * (sy + var.height)
            if score < best_score:
                best_score = score
                best_choice = (var, sx, sy)

    if best_choice is None:
        return False

    var, fx, fy = best_choice
    board.add(board.make_item(set_id, var, fx, fy))
    return True


def _pack_one_set(
    board: _SpatialBoard,
    set_id: int,
    ordered_pieces: List[Tuple[str, float, List[_PieceVariant]]],
    slide_passes: int = 1,
    rng: Optional[random.Random] = None,
    max_variants: int = 3,
    deadline: Optional[float] = None,
) -> bool:
    checkpoint = len(board.items)
    for _, _, variants in ordered_pieces:
        if _STOP_REQUESTED or (deadline is not None and time.monotonic() >= deadline):
            board.rollback_to(checkpoint)
            return False
        if not _place_one_piece_fast(
            board,
            set_id=set_id,
            variants=variants,
            slide_passes=slide_passes,
            rng=rng,
            max_variants=max_variants,
        ):
            board.rollback_to(checkpoint)
            return False
    return True


def _interlock_tile_cluster(
    L: float,
    W: float,
    cluster_items: List[_PlacedItem],
    sets_per_cluster: int,
    n_max: int,
    deadline: Optional[float] = None,
    on_set_added: Optional[Any] = None,
) -> Tuple[_SpatialBoard, int]:
    """
    Tile a compact cluster horizontally across [0, L] by finding the EXACT minimum
    interlocking shift dx via binary search, then sliding each copy tightly!
    """
    board = _SpatialBoard(L, W, gap=SAFE_GAP)
    if not cluster_items:
        return (board, 0)

    c_min_x = min(it.bbox[0] for it in cluster_items)
    norm_cluster = [_shift_item(it, -c_min_x, 0.0, it.set_id) for it in cluster_items]
    cluster_w = max(it.bbox[2] for it in norm_cluster)
    if cluster_w > L:
        return (board, 0)

    # Place first cluster at x = 0
    for it in norm_cluster:
        board.add(it)
    cur_sets = sets_per_cluster
    if on_set_added is not None:
        on_set_added(cur_sets, board)

    if cur_sets >= n_max or cluster_w + SAFE_GAP >= L:
        return (board, cur_sets)

    # Binary search minimum exact horizontal shift dx for the second copy against copy 1
    hi = cluster_w + SAFE_GAP + 0.05
    if hi + cluster_w > L:
        # Even un-interlocked copy 2 might interlock inside L! Try hi = L - cluster_w if valid
        if board.fits_cluster_exact(norm_cluster, L - cluster_w):
            hi = L - cluster_w
        else:
            return (board, cur_sets)

    lo = max(0.0, cluster_w * 0.25)
    for _ in range(9):
        if _STOP_REQUESTED or (deadline is not None and time.monotonic() >= deadline):
            break
        mid = 0.5 * (lo + hi)
        if board.fits_cluster_exact(norm_cluster, mid):
            hi = mid
        else:
            lo = mid

    pitch = hi + 0.02
    # Tile copies using exact pitch (verifying exact fit against ALL prior items!)
    copy_idx = 1
    while cur_sets + sets_per_cluster <= n_max:
        if _STOP_REQUESTED or (deadline is not None and time.monotonic() >= deadline):
            break
        dx = copy_idx * pitch
        if dx + cluster_w > L:
            break
        # Verify exact clearance (guards against multi-copy overlap if pitch < 0.5*cluster_w)
        if not board.fits_cluster_exact(norm_cluster, dx):
            # Bump dx slightly until clear
            found_dx = None
            step = max(5.0, cluster_w * 0.05)
            probe = dx + step
            while probe + cluster_w <= L:
                if board.fits_cluster_exact(norm_cluster, probe):
                    found_dx = probe
                    break
                probe += step
            if found_dx is None:
                break
            dx = found_dx

        for it in norm_cluster:
            new_sid = copy_idx * sets_per_cluster + it.set_id
            board.add(_shift_item(it, dx, 0.0, new_sid))
        cur_sets += sets_per_cluster
        copy_idx += 1
        if on_set_added is not None:
            on_set_added(cur_sets, board)

    return (board, cur_sets)


class _ProgressWriter:
    def __init__(
        self,
        output_path: Path,
        progress_path: Optional[Path],
        fabric_area: float,
        set_area: float,
        start_time: float,
    ) -> None:
        self.output_path = output_path
        self.progress_path = progress_path
        self.fabric_area = fabric_area
        self.set_area = set_area
        self.start_time = start_time
        self.best_n = -1
        self.best_max_x = float("inf")

    def _elapsed_ms(self) -> int:
        return int((time.monotonic() - self.start_time) * 1000)

    def _write_output_atomic(self, placements: List[Dict[str, Any]]) -> None:
        tmp = self.output_path.with_suffix(".json.tmp")
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump({"placements": placements}, f, separators=(",", ":"))
            f.flush()
        for attempt in range(5):
            try:
                os.replace(tmp, self.output_path)
                return
            except PermissionError:
                if attempt < 4:
                    time.sleep(0.02)
                else:
                    raise

    def emit(self, stage: str, n: int, is_final: bool = False) -> None:
        used = n * self.set_area
        waste = max(0.0, self.fabric_area - used)
        util = (used / self.fabric_area) if self.fabric_area > 0 else 0.0
        rec = {
            "ts_ms": self._elapsed_ms(),
            "stage": stage,
            "n": n,
            "waste_area": round(waste, 4),
            "utilization": round(util, 6),
            "is_final": is_final,
        }
        if self.progress_path is not None:
            with open(self.progress_path, "a", encoding="utf-8") as f:
                f.write(json.dumps(rec) + "\n")
                f.flush()

    def maybe_publish(self, stage: str, n: int, max_x: float, placements: List[Dict[str, Any]]) -> bool:
        improved = (n > self.best_n) or (n == self.best_n and n > 0 and max_x < self.best_max_x - 3.0)
        if improved:
            self.best_n = n
            self.best_max_x = max_x
            self._write_output_atomic(placements)
            self.emit(stage=stage, n=n, is_final=False)
            return True
        return False

    def finalize(self, stage: str) -> None:
        if self.best_n < 0:
            self.best_n = 0
            self._write_output_atomic([])
        self.emit(stage=stage, n=self.best_n, is_final=True)


def run_fallback_solver(
    input_path: Path,
    output_path: Path,
    time_limit: float = 15.0,
    threads: int = 1,
    seed: int = 42,
    strategy: str = "auto",
    progress_jsonl: Optional[Path] = None,
) -> int:
    global _STOP_REQUESTED
    _STOP_REQUESTED = False

    start = time.monotonic()
    deadline = start + max(1.0, float(time_limit))

    with open(input_path, "r", encoding="utf-8") as f:
        input_data = json.load(f)

    L = float(input_data["L"])
    W = float(input_data["W"])
    fabric_area = L * W
    pieces = input_data.get("pieces", [])

    angle_mode = "fast" if strategy == "fast" else ("rich" if strategy == "gls" else "standard")
    set_items, set_area = _build_piece_variants(pieces, angle_mode=angle_mode)
    n_max = int(fabric_area // set_area) if set_area > 1e-9 else 0

    if progress_jsonl is not None:
        progress_jsonl.parent.mkdir(parents=True, exist_ok=True)
        progress_jsonl.write_text("", encoding="utf-8")
    output_path.parent.mkdir(parents=True, exist_ok=True)

    writer = _ProgressWriter(output_path, progress_jsonl, fabric_area, set_area, start)
    writer.emit(stage="init", n=0, is_final=False)

    rng = random.Random(seed)
    base_ordered = sorted(set_items, key=lambda x: x[1], reverse=True)

    # --- STAGE 1: Fast Single-Set Proto + Interlocked Tiling ---
    proto1 = _SpatialBoard(L, W, gap=SAFE_GAP)
    if _pack_one_set(proto1, 1, base_ordered, slide_passes=1, rng=None, max_variants=3, deadline=deadline):
        writer.maybe_publish("fast_bl", 1, proto1.max_x(), proto1.to_placements())

        def _on_tiled(cur_n: int, brd: _SpatialBoard) -> None:
            writer.maybe_publish("fast_bl", cur_n, brd.max_x(), brd.to_placements())

        tiled, cur_n = _interlock_tile_cluster(
            L, W, proto1.items, sets_per_cluster=1, n_max=n_max, deadline=deadline, on_set_added=_on_tiled
        )
        # Pack residual right-end space set-by-set
        while cur_n < n_max and not _STOP_REQUESTED and time.monotonic() < deadline:
            if not _pack_one_set(tiled, cur_n + 1, base_ordered, slide_passes=1, rng=None, max_variants=2, deadline=deadline):
                break
            cur_n += 1
            writer.maybe_publish("fast_bl", cur_n, tiled.max_x(), tiled.to_placements())

    if strategy == "fast" or writer.best_n >= n_max:
        writer.finalize("fast_bl")
        return 0

    # --- STAGE 2: 180-Degree Dipole Block Tiling + Multi-Ordering ---
    if strategy in ("block", "auto", "gls") and not _STOP_REQUESTED and time.monotonic() < deadline and writer.best_n < n_max:
        writer.emit(stage="block_tiling", n=max(0, writer.best_n), is_final=False)

        orderings = [
            base_ordered,
            sorted(set_items, key=lambda x: max(x[2][0].width, x[2][0].height), reverse=True),
            sorted(set_items, key=lambda x: x[2][0].height, reverse=True),
        ]
        for ord_idx, ordered in enumerate(orderings):
            if _STOP_REQUESTED or time.monotonic() >= deadline or writer.best_n >= n_max:
                break
            proto = _SpatialBoard(L, W, gap=SAFE_GAP)
            if not _pack_one_set(proto, 1, ordered, slide_passes=2, rng=None, max_variants=4, deadline=deadline):
                continue

            # Try 1-set interlock tiling
            b1, n1 = _interlock_tile_cluster(L, W, proto.items, 1, n_max, deadline=deadline)
            while n1 < n_max and not _STOP_REQUESTED and time.monotonic() < deadline:
                if not _pack_one_set(b1, n1 + 1, ordered, slide_passes=1, max_variants=2, deadline=deadline):
                    break
                n1 += 1
            writer.maybe_publish("block_tiling", n1, b1.max_x(), b1.to_placements())

            # Try 180-deg dipole (Set 1 + rotated 180° Set 2 interlocked tightly!)
            if n_max >= 2 and not _STOP_REQUESTED and time.monotonic() < deadline and writer.best_n < n_max:
                bw = proto.max_x()
                rot_set2 = _rotate180_cluster(proto.items, bw, W, new_set_id=2)
                dipole_board = _SpatialBoard(L, W, gap=SAFE_GAP)
                for it in proto.items:
                    dipole_board.add(it)
                hi = bw + SAFE_GAP + 0.05
                if hi + bw <= L:
                    lo = 0.0
                    for _ in range(9):
                        mid = 0.5 * (lo + hi)
                        if dipole_board.fits_cluster_exact(rot_set2, mid):
                            hi = mid
                        else:
                            lo = mid
                    for it in rot_set2:
                        dipole_board.add(_shift_item(it, hi + 0.02, 0.0, 2))
                    b2, n2 = _interlock_tile_cluster(L, W, dipole_board.items, 2, n_max, deadline=deadline)
                    while n2 < n_max and not _STOP_REQUESTED and time.monotonic() < deadline:
                        if not _pack_one_set(b2, n2 + 1, ordered, slide_passes=1, max_variants=2, deadline=deadline):
                            break
                        n2 += 1
                    writer.maybe_publish("block_tiling", n2, b2.max_x(), b2.to_placements())

        if strategy == "block" or writer.best_n >= n_max:
            writer.finalize("block_tiling")
            return 0

    # --- STAGE 3: Multi-Start GLS Refinement ---
    if strategy in ("gls", "auto") and not _STOP_REQUESTED and time.monotonic() < deadline and writer.best_n < n_max:
        writer.emit(stage="gls_refine", n=max(0, writer.best_n), is_final=False)
        rich_items, _ = _build_piece_variants(pieces, angle_mode="rich")
        last_heartbeat = time.monotonic()
        iteration = 0

        # Auto caps GLS demo pass to responsive 6-10s if user left a large time_limit; gls uses full time_limit
        gls_end = deadline if strategy == "gls" else min(deadline, start + min(float(time_limit), 8.0))

        while not _STOP_REQUESTED and time.monotonic() < gls_end and writer.best_n < n_max:
            iteration += 1
            ordered = sorted(
                rich_items,
                key=lambda x: x[1] * rng.uniform(0.45, 1.55),
                reverse=True,
            )
            proto = _SpatialBoard(L, W, gap=SAFE_GAP)
            if _pack_one_set(proto, 1, ordered, slide_passes=2, rng=rng, max_variants=4, deadline=gls_end):
                # Alternate between 1-set interlock and 2-set dipole interlock
                if iteration % 2 == 1 or n_max < 2:
                    brd, cur_n = _interlock_tile_cluster(L, W, proto.items, 1, n_max, deadline=gls_end)
                else:
                    bw = proto.max_x()
                    rot2 = _rotate180_cluster(proto.items, bw, W, new_set_id=2)
                    dip = _SpatialBoard(L, W, gap=SAFE_GAP)
                    for it in proto.items:
                        dip.add(it)
                    hi = bw + SAFE_GAP + 0.05
                    if hi + bw <= L:
                        lo = 0.0
                        for _ in range(8):
                            mid = 0.5 * (lo + hi)
                            if dip.fits_cluster_exact(rot2, mid):
                                hi = mid
                            else:
                                lo = mid
                        for it in rot2:
                            dip.add(_shift_item(it, hi + 0.02, 0.0, 2))
                        brd, cur_n = _interlock_tile_cluster(L, W, dip.items, 2, n_max, deadline=gls_end)
                    else:
                        brd, cur_n = _interlock_tile_cluster(L, W, proto.items, 1, n_max, deadline=gls_end)

                while cur_n < n_max and not _STOP_REQUESTED and time.monotonic() < gls_end:
                    if not _pack_one_set(brd, cur_n + 1, ordered, slide_passes=1, rng=rng, max_variants=2, deadline=gls_end):
                        break
                    cur_n += 1

                if writer.maybe_publish("gls_refine", cur_n, brd.max_x(), brd.to_placements()):
                    last_heartbeat = time.monotonic()

            now = time.monotonic()
            if now - last_heartbeat >= 0.55:
                writer.emit(stage="gls_refine", n=max(0, writer.best_n), is_final=False)
                last_heartbeat = now

    writer.finalize("done")
    return 0


def main() -> int:
    signal.signal(signal.SIGTERM, _handle_sigterm)
    signal.signal(signal.SIGINT, _handle_sigterm)

    parser = argparse.ArgumentParser(description="MarkerFlow Studio Fallback Demo Solver")
    parser.add_argument("--input", required=True, help="Path to input JSON")
    parser.add_argument("--output", required=True, help="Path to output JSON")
    parser.add_argument("--time-limit", type=float, default=15.0, help="Time limit in seconds")
    parser.add_argument("--threads", type=int, default=1, help="Number of threads")
    parser.add_argument("--seed", type=int, default=42, help="Random seed")
    parser.add_argument("--strategy", default="auto", choices=["auto", "fast", "block", "gls"])
    parser.add_argument("--rotation-mode", default="free", choices=["free", "ortho90"])
    parser.add_argument("--progress-jsonl", default=None, help="Path to progress JSONL file")
    args = parser.parse_args()

    return run_fallback_solver(
        input_path=Path(args.input),
        output_path=Path(args.output),
        time_limit=args.time_limit,
        threads=args.threads,
        seed=args.seed,
        strategy=args.strategy,
        progress_jsonl=Path(args.progress_jsonl) if args.progress_jsonl else None,
    )


if __name__ == "__main__":
    raise SystemExit(main())
