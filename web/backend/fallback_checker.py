"""
Exact Fallback Checker for MarkerFlow Studio.
Produces the exact JSON verification schema required by the competition contract,
plus tightest_gap metadata for the CAD Zoom-to-Tightest-Gap inspection tool.
"""

from __future__ import annotations

import math
from collections import defaultdict
from dataclasses import dataclass
from typing import Any, Dict, List, Optional, Tuple

import numpy as np

from .geometry import (
    aabb_distance,
    circle_area,
    circle_bbox,
    circle_circle_distance,
    circle_polygon_distance,
    is_circle_piece,
    polygon_area,
    polygon_bbox,
    polygon_centroid,
    polygon_polygon_distance,
    rigid_transform_error,
)

STRICT_EPS = 1e-6
CLEARANCE_REQ_MM = 1.0
CLEARANCE_TOL = STRICT_EPS
BOUND_TOL = STRICT_EPS
RIGID_TOL_MM = STRICT_EPS


@dataclass
class _PlacedGeom:
    idx: int
    set_id: int
    piece_id: str
    is_circle: bool
    bbox: Tuple[float, float, float, float]
    center: Tuple[float, float]
    radius: float = 0.0
    vertices: Optional[np.ndarray] = None


def _exact_pair_distance(
    a: _PlacedGeom,
    b: _PlacedGeom,
) -> Tuple[float, Tuple[float, float], Tuple[float, float]]:
    if a.is_circle and b.is_circle:
        return circle_circle_distance(a.center, a.radius, b.center, b.radius)
    if a.is_circle and not b.is_circle:
        assert b.vertices is not None
        return circle_polygon_distance(a.center, a.radius, b.vertices)
    if not a.is_circle and b.is_circle:
        assert a.vertices is not None
        d, pb, pa = circle_polygon_distance(b.center, b.radius, a.vertices)
        return (d, pa, pb)
    assert a.vertices is not None and b.vertices is not None
    return polygon_polygon_distance(a.vertices, b.vertices)


def _extract_geoms(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
) -> Tuple[List[_PlacedGeom], Dict[str, Dict[str, Any]]]:
    piece_map: Dict[str, Dict[str, Any]] = {
        str(p["id"]): p for p in input_data.get("pieces", [])
    }
    geoms: List[_PlacedGeom] = []
    for idx, pl in enumerate(output_data.get("placements", [])):
        pid = str(pl.get("piece_id", ""))
        sid = int(pl.get("set_id", -1))
        spec = piece_map.get(pid)
        if spec is None:
            continue
        if is_circle_piece(spec):
            center_raw = pl.get("center")
            if not isinstance(center_raw, (list, tuple)) or len(center_raw) != 2:
                continue
            c = (float(center_raw[0]), float(center_raw[1]))
            r = float(spec["radius"])
            geoms.append(_PlacedGeom(
                idx=idx,
                set_id=sid,
                piece_id=pid,
                is_circle=True,
                bbox=circle_bbox(c, r),
                center=c,
                radius=r,
            ))
        else:
            verts_raw = pl.get("vertices")
            if not isinstance(verts_raw, list) or len(verts_raw) < 3:
                continue
            pts = np.asarray(verts_raw, dtype=np.float64)
            if pts.ndim != 2 or pts.shape[1] != 2:
                continue
            geoms.append(_PlacedGeom(
                idx=idx,
                set_id=sid,
                piece_id=pid,
                is_circle=False,
                bbox=polygon_bbox(pts),
                center=polygon_centroid(pts),
                vertices=pts,
            ))
    return geoms, piece_map


def compute_tightest_gap(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
) -> Optional[Dict[str, Any]]:
    """Fast exact tightest-gap finder using sorted-X sweep line."""
    geoms, _ = _extract_geoms(input_data, output_data)
    if len(geoms) < 2:
        return None
    order = sorted(range(len(geoms)), key=lambda i: geoms[i].bbox[0])
    best_dist = float("inf")
    best_info: Optional[Dict[str, Any]] = None

    m = len(order)
    for ii in range(m):
        a = geoms[order[ii]]
        axmax = a.bbox[2]
        for jj in range(ii + 1, m):
            b = geoms[order[jj]]
            if b.bbox[0] - axmax > best_dist:
                break
            if aabb_distance(a.bbox, b.bbox) > best_dist:
                continue
            dist, pa, pb = _exact_pair_distance(a, b)
            if dist < best_dist:
                best_dist = dist
                best_info = {
                    "distance_mm": round(float(dist), 6),
                    "piece_a": a.idx,
                    "piece_b": b.idx,
                    "set_a": a.set_id,
                    "set_b": b.set_id,
                    "piece_id_a": a.piece_id,
                    "piece_id_b": b.piece_id,
                    "point_a": [round(pa[0], 4), round(pa[1], 4)],
                    "point_b": [round(pb[0], 4), round(pb[1], 4)],
                    "midpoint": [round(0.5 * (pa[0] + pb[0]), 4), round(0.5 * (pa[1] + pb[1]), 4)],
                }
    return best_info


def check_solution(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
) -> Dict[str, Any]:
    """
    Validate a marker-making solution against all geometric and set-completeness rules.
    """
    L = float(input_data["L"])
    W = float(input_data["W"])
    fabric_area = L * W

    piece_specs: Dict[str, Dict[str, Any]] = {}
    src_poly_cache: Dict[str, np.ndarray] = {}
    set_area = 0.0
    expected_counts: Dict[str, int] = {}

    for p in input_data.get("pieces", []):
        pid = str(p["id"])
        qty = int(p.get("quantity", 1))
        piece_specs[pid] = p
        expected_counts[pid] = qty
        if is_circle_piece(p):
            set_area += circle_area(float(p["radius"])) * qty
        else:
            pts = np.asarray(p["vertices"], dtype=np.float64)
            src_poly_cache[pid] = pts
            set_area += polygon_area(pts) * qty

    placements = output_data.get("placements", [])
    if not isinstance(placements, list):
        return {
            "valid": False,
            "n": 0,
            "raw_set_count": 0,
            "invalid_set_ids": [],
            "fabric_area": round(fabric_area, 4),
            "set_area": round(set_area, 4),
            "waste_area": round(fabric_area, 4),
            "utilization": 0.0,
            "min_clearance_mm": None,
            "max_rigid_error_mm": 0.0,
            "errors": [{
                "code": "SCHEMA_ERROR",
                "set_ids": [],
                "piece_indices": [],
                "message": "Output JSON must contain a 'placements' list.",
                "location": [L * 0.5, W * 0.5],
            }],
            "tightest_gap": None,
        }

    errors: List[Dict[str, Any]] = []
    invalid_sets = set()
    set_piece_counts: Dict[int, Dict[str, int]] = defaultdict(lambda: defaultdict(int))
    all_set_ids = set()
    geoms: List[_PlacedGeom] = []
    max_rigid_err = 0.0

    for idx, pl in enumerate(placements):
        if not isinstance(pl, dict):
            errors.append({
                "code": "SCHEMA_ERROR",
                "set_ids": [],
                "piece_indices": [idx],
                "message": f"Placement #{idx} is not an object.",
                "location": [L * 0.5, W * 0.5],
            })
            continue

        sid = pl.get("set_id")
        pid = pl.get("piece_id")
        if sid is None or not isinstance(sid, int) or sid < 1:
            errors.append({
                "code": "INVALID_SET_ID",
                "set_ids": [sid] if isinstance(sid, int) else [],
                "piece_indices": [idx],
                "message": f"Placement #{idx} has invalid set_id: {sid!r}.",
                "location": [0.0, 0.0],
            })
            if isinstance(sid, int):
                invalid_sets.add(sid)
            continue

        all_set_ids.add(sid)
        pid_str = str(pid)
        if pid_str not in piece_specs:
            errors.append({
                "code": "UNKNOWN_PIECE_ID",
                "set_ids": [sid],
                "piece_indices": [idx],
                "message": f"Placement #{idx} references unknown piece_id '{pid_str}'.",
                "location": [0.0, 0.0],
            })
            invalid_sets.add(sid)
            continue

        set_piece_counts[sid][pid_str] += 1
        spec = piece_specs[pid_str]

        if is_circle_piece(spec):
            center_raw = pl.get("center")
            if not isinstance(center_raw, (list, tuple)) or len(center_raw) != 2:
                errors.append({
                    "code": "INVALID_CIRCLE_GEOMETRY",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Circle placement #{idx} ({pid_str}, set {sid}) missing valid [x, y] center.",
                    "location": [0.0, 0.0],
                })
                invalid_sets.add(sid)
                continue
            cx, cy = float(center_raw[0]), float(center_raw[1])
            r = float(spec["radius"])
            if not (math.isfinite(cx) and math.isfinite(cy)):
                errors.append({
                    "code": "NON_FINITE_COORD",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Circle placement #{idx} contains non-finite coordinates.",
                    "location": [0.0, 0.0],
                })
                invalid_sets.add(sid)
                continue

            # Boundary check
            oob_pts = []
            if cx - r < -BOUND_TOL:
                oob_pts.append((cx - r, cy))
            if cx + r > L + BOUND_TOL:
                oob_pts.append((cx + r, cy))
            if cy - r < -BOUND_TOL:
                oob_pts.append((cx, cy - r))
            if cy + r > W + BOUND_TOL:
                oob_pts.append((cx, cy + r))
            if oob_pts:
                invalid_sets.add(sid)
                px, py = oob_pts[0]
                errors.append({
                    "code": "OUT_OF_BOUNDS",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Circle {pid_str} (set {sid}) extends outside fabric [0,{L}]x[0,{W}] at ({px:.2f}, {py:.2f}).",
                    "location": [round(max(0.0, min(L, px)), 3), round(max(0.0, min(W, py)), 3)],
                })

            geoms.append(_PlacedGeom(
                idx=idx,
                set_id=sid,
                piece_id=pid_str,
                is_circle=True,
                bbox=circle_bbox((cx, cy), r),
                center=(cx, cy),
                radius=r,
            ))
        else:
            verts_raw = pl.get("vertices")
            if not isinstance(verts_raw, list) or len(verts_raw) < 3:
                errors.append({
                    "code": "INVALID_POLYGON_GEOMETRY",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Polygon placement #{idx} ({pid_str}, set {sid}) has invalid vertices.",
                    "location": [0.0, 0.0],
                })
                invalid_sets.add(sid)
                continue

            pts = np.asarray(verts_raw, dtype=np.float64)
            if pts.ndim != 2 or pts.shape[1] != 2 or not np.all(np.isfinite(pts)):
                errors.append({
                    "code": "NON_FINITE_COORD",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Polygon placement #{idx} ({pid_str}, set {sid}) has malformed/non-finite vertices.",
                    "location": [0.0, 0.0],
                })
                invalid_sets.add(sid)
                continue

            centroid = polygon_centroid(pts)

            # Rigid non-flipped transform check
            src_pts = src_poly_cache[pid_str]
            r_err, _, looks_flipped = rigid_transform_error(src_pts, pts)
            if math.isfinite(r_err):
                max_rigid_err = max(max_rigid_err, r_err)
            if r_err > RIGID_TOL_MM:
                invalid_sets.add(sid)
                code = "FLIPPED_PIECE" if looks_flipped else "RIGID_TRANSFORM_ERROR"
                msg = (
                    f"Piece {pid_str} (set {sid}) appears flipped/mirrored (forbidden; rigid err={r_err:.3e} mm > 1e-6 mm)."
                    if looks_flipped
                    else f"Piece {pid_str} (set {sid}) failed rigid shape congruence (max error={r_err:.3e} mm > 1e-6 mm)."
                )
                errors.append({
                    "code": code,
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": msg,
                    "location": [round(centroid[0], 3), round(centroid[1], 3)],
                })

            # Boundary check
            xmin, ymin, xmax, ymax = polygon_bbox(pts)
            if xmin < -BOUND_TOL or ymin < -BOUND_TOL or xmax > L + BOUND_TOL or ymax > W + BOUND_TOL:
                invalid_sets.add(sid)
                # Find worst offending vertex
                violations = (
                    np.maximum(0.0, -pts[:, 0])
                    + np.maximum(0.0, pts[:, 0] - L)
                    + np.maximum(0.0, -pts[:, 1])
                    + np.maximum(0.0, pts[:, 1] - W)
                )
                worst_i = int(np.argmax(violations))
                wx, wy = float(pts[worst_i, 0]), float(pts[worst_i, 1])
                errors.append({
                    "code": "OUT_OF_BOUNDS",
                    "set_ids": [sid],
                    "piece_indices": [idx],
                    "message": f"Polygon {pid_str} (set {sid}) vertex ({wx:.2f}, {wy:.2f}) exceeds fabric [0,{L}]x[0,{W}].",
                    "location": [round(wx, 3), round(wy, 3)],
                })

            geoms.append(_PlacedGeom(
                idx=idx,
                set_id=sid,
                piece_id=pid_str,
                is_circle=False,
                bbox=(xmin, ymin, xmax, ymax),
                center=centroid,
                vertices=pts,
            ))

    # Set completeness check
    for sid in sorted(all_set_ids):
        counts = set_piece_counts[sid]
        missing = []
        extra = []
        for pid, req_qty in expected_counts.items():
            got = counts.get(pid, 0)
            if got < req_qty:
                missing.append(f"{pid} ({got}/{req_qty})")
            elif got > req_qty:
                extra.append(f"{pid} ({got}/{req_qty})")
        if missing or extra:
            invalid_sets.add(sid)
            # Use centroid of first piece in this set if available
            loc = [L * 0.5, W * 0.5]
            for g in geoms:
                if g.set_id == sid:
                    loc = [round(g.center[0], 3), round(g.center[1], 3)]
                    break
            parts = []
            if missing:
                parts.append("missing: " + ", ".join(missing))
            if extra:
                parts.append("extra: " + ", ".join(extra))
            errors.append({
                "code": "INCOMPLETE_SET",
                "set_ids": [sid],
                "piece_indices": [g.idx for g in geoms if g.set_id == sid][:4],
                "message": f"Set #{sid} is incomplete ({'; '.join(parts)}).",
                "location": loc,
            })

    # Exact pairwise clearance & overlap check (sorted-X sweep-line broadphase + exact narrowphase)
    min_clearance: Optional[float] = None
    tightest_gap: Optional[Dict[str, Any]] = None
    max_reported_pair_errors = 200
    pair_error_count = 0

    if len(geoms) >= 2:
        order = sorted(range(len(geoms)), key=lambda i: geoms[i].bbox[0])
        best_dist = float("inf")
        m = len(order)
        for ii in range(m):
            a = geoms[order[ii]]
            axmax = a.bbox[2]
            for jj in range(ii + 1, m):
                b = geoms[order[jj]]
                search_bound = max(best_dist, CLEARANCE_REQ_MM + 1e-3)
                if b.bbox[0] - axmax > search_bound:
                    break
                if aabb_distance(a.bbox, b.bbox) > search_bound:
                    continue
                dist, pa, pb = _exact_pair_distance(a, b)
                if dist < best_dist:
                    best_dist = dist
                    tightest_gap = {
                        "distance_mm": round(float(dist), 6),
                        "piece_a": a.idx,
                        "piece_b": b.idx,
                        "set_a": a.set_id,
                        "set_b": b.set_id,
                        "piece_id_a": a.piece_id,
                        "piece_id_b": b.piece_id,
                        "point_a": [round(pa[0], 4), round(pa[1], 4)],
                        "point_b": [round(pb[0], 4), round(pb[1], 4)],
                        "midpoint": [round(0.5 * (pa[0] + pb[0]), 4), round(0.5 * (pa[1] + pb[1]), 4)],
                    }
                if dist < CLEARANCE_REQ_MM - CLEARANCE_TOL:
                    invalid_sets.add(a.set_id)
                    invalid_sets.add(b.set_id)
                    if pair_error_count < max_reported_pair_errors:
                        pair_error_count += 1
                        loc = [round(0.5 * (pa[0] + pb[0]), 3), round(0.5 * (pa[1] + pb[1]), 3)]
                        sids = sorted({a.set_id, b.set_id})
                        if dist <= 1e-6:
                            errors.append({
                                "code": "OVERLAP",
                                "set_ids": sids,
                                "piece_indices": [a.idx, b.idx],
                                "message": (
                                    f"Overlap between {a.piece_id} (set {a.set_id}) and "
                                    f"{b.piece_id} (set {b.set_id}) at ({loc[0]:.1f}, {loc[1]:.1f})."
                                ),
                                "location": loc,
                            })
                        else:
                            errors.append({
                                "code": "CLEARANCE_VIOLATION",
                                "set_ids": sids,
                                "piece_indices": [a.idx, b.idx],
                                "message": (
                                    f"Clearance {dist:.4f} mm < 1.0 mm between {a.piece_id} (set {a.set_id}) "
                                    f"and {b.piece_id} (set {b.set_id})."
                                ),
                                "location": loc,
                            })
        if math.isfinite(best_dist):
            min_clearance = round(float(best_dist), 5)

    raw_set_count = len(all_set_ids)
    invalid_set_ids = sorted(invalid_sets)
    is_valid = len(errors) == 0 and len(invalid_set_ids) == 0

    # All-or-nothing BTC scoring rule: any violation yields n=0, waste_area=fabric_area, utilization=0.0
    if is_valid:
        valid_set_count = raw_set_count
        used_area = valid_set_count * set_area
        waste_area = max(0.0, fabric_area - used_area)
        utilization = (used_area / fabric_area) if fabric_area > 0 else 0.0
    else:
        valid_set_count = 0
        waste_area = fabric_area
        utilization = 0.0

    return {
        "valid": is_valid,
        "n": valid_set_count,
        "raw_set_count": raw_set_count,
        "invalid_set_ids": invalid_set_ids,
        "fabric_area": round(fabric_area, 4),
        "set_area": round(set_area, 4),
        "waste_area": round(waste_area, 4),
        "utilization": round(utilization, 6),
        "min_clearance_mm": min_clearance,
        "max_rigid_error_mm": round(float(max_rigid_err), 12),
        "errors": errors,
        "tightest_gap": tightest_gap,
    }
