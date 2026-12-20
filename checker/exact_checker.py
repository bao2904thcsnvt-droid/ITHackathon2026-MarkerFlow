#!/usr/bin/env python3
"""Exact IEEE-754 vector checker for IT Hackathon 2026 (Fabric Cutting Layout).

Pure Python standard library implementation adhering strictly to the official
problem specification and verified against https://it-hackathon-2026.vercel.app/.

Locked Public API:
    check_solution(input_data: dict, output_data: dict) -> dict

CLI:
    python checker/exact_checker.py --input <in.json> --output <out.json> --json
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from collections import defaultdict
from dataclasses import dataclass
from typing import Any

EPS: float = 1e-6
KERF_GAP: float = 1.0
MIN_CLEARANCE: float = KERF_GAP - EPS
_ZERO_DIST2_TOL: float = 1e-24


def _is_real_number(val: Any) -> bool:
    return isinstance(val, (int, float)) and not isinstance(val, bool) and math.isfinite(float(val))


def _is_strict_int(val: Any) -> bool:
    return isinstance(val, int) and not isinstance(val, bool)


def _signed_area(verts: list[tuple[float, float]]) -> float:
    n = len(verts)
    if n < 3:
        return 0.0
    total = 0.0
    x1, y1 = verts[n - 1]
    for x2, y2 in verts:
        total += x1 * y2 - x2 * y1
        x1, y1 = x2, y2
    return 0.5 * total


def _polygon_area(verts: list[tuple[float, float]]) -> float:
    return abs(_signed_area(verts))


@dataclass(slots=True)
class _PieceSpec:
    piece_id: str
    quantity: int
    is_circle: bool
    radius: float
    vertices: list[tuple[float, float]]
    mean_x: float
    mean_y: float
    centered: list[tuple[float, float]]
    area: float
    signed_area: float
    rms_radius: float


@dataclass(slots=True)
class _FittedPiece:
    placement_idx: int
    set_id: int
    piece_id: str
    is_circle: bool
    cx: float
    cy: float
    radius: float
    vertices: list[tuple[float, float]]
    # Precomputed edges: (x1, y1, x2, y2, dx, dy, len2, minx, miny, maxx, maxy)
    edges: list[tuple[float, float, float, float, float, float, float, float, float, float, float]]
    min_x: float
    min_y: float
    max_x: float
    max_y: float


def _parse_input_specs(input_data: dict[str, Any]) -> tuple[float, float, dict[str, _PieceSpec], float]:
    if not isinstance(input_data, dict):
        raise ValueError("Input JSON root must be an object.")
    if "L" not in input_data or "W" not in input_data or "pieces" not in input_data:
        raise ValueError("Input JSON must contain 'L', 'W', and 'pieces'.")
    L_val = input_data["L"]
    W_val = input_data["W"]
    if not _is_real_number(L_val) or not _is_real_number(W_val):
        raise ValueError("Input 'L' and 'W' must be finite numbers.")
    L = float(L_val)
    W = float(W_val)
    if L <= 0.0 or W <= 0.0:
        raise ValueError("Input 'L' and 'W' must be positive.")

    raw_pieces = input_data["pieces"]
    if not isinstance(raw_pieces, list):
        raise ValueError("Input 'pieces' must be a list.")

    specs: dict[str, _PieceSpec] = {}
    set_area = 0.0

    for item in raw_pieces:
        if not isinstance(item, dict):
            raise ValueError("Each piece definition must be an object.")
        pid = item.get("id")
        qty = item.get("quantity")
        if not isinstance(pid, str) or not pid:
            raise ValueError("Piece 'id' must be a non-empty string.")
        if pid in specs:
            raise ValueError(f"Duplicate piece id '{pid}' in input.")
        if not _is_strict_int(qty) or qty < 1:
            raise ValueError(f"Piece '{pid}' must have integer quantity >= 1.")

        has_verts = "vertices" in item and item["vertices"] is not None
        has_radius = "radius" in item and item["radius"] is not None
        if has_verts == has_radius:
            raise ValueError(f"Piece '{pid}' must define exactly one of 'vertices' or 'radius'.")

        if has_radius:
            r_raw = item["radius"]
            if not _is_real_number(r_raw) or float(r_raw) <= 0.0:
                raise ValueError(f"Circle piece '{pid}' must have positive finite radius.")
            r = float(r_raw)
            area = math.pi * r * r
            specs[pid] = _PieceSpec(
                piece_id=pid,
                quantity=qty,
                is_circle=True,
                radius=r,
                vertices=[],
                mean_x=0.0,
                mean_y=0.0,
                centered=[],
                area=area,
                signed_area=area,
                rms_radius=r,
            )
            set_area += qty * area
        else:
            raw_v = item["vertices"]
            if not isinstance(raw_v, list) or len(raw_v) < 3:
                raise ValueError(f"Polygon piece '{pid}' must have at least 3 vertices.")
            verts: list[tuple[float, float]] = []
            for pt in raw_v:
                if not isinstance(pt, (list, tuple)) or len(pt) != 2:
                    raise ValueError(f"Polygon piece '{pid}' has malformed vertex.")
                if not (_is_real_number(pt[0]) and _is_real_number(pt[1])):
                    raise ValueError(f"Polygon piece '{pid}' has non-finite vertex coordinate.")
                verts.append((float(pt[0]), float(pt[1])))
            m = len(verts)
            mx = sum(v[0] for v in verts) / m
            my = sum(v[1] for v in verts) / m
            centered = [(v[0] - mx, v[1] - my) for v in verts]
            rms = math.sqrt(sum(cx * cx + cy * cy for cx, cy in centered) / m)
            s_area = _signed_area(verts)
            area = abs(s_area)
            specs[pid] = _PieceSpec(
                piece_id=pid,
                quantity=qty,
                is_circle=False,
                radius=0.0,
                vertices=verts,
                mean_x=mx,
                mean_y=my,
                centered=centered,
                area=area,
                signed_area=s_area,
                rms_radius=rms,
            )
            set_area += qty * area

    return L, W, specs, set_area


def _build_edges(
    verts: list[tuple[float, float]],
) -> tuple[
    list[tuple[float, float, float, float, float, float, float, float, float, float, float]],
    float,
    float,
    float,
    float,
]:
    n = len(verts)
    edges = []
    min_x = math.inf
    min_y = math.inf
    max_x = -math.inf
    max_y = -math.inf
    x1, y1 = verts[n - 1]
    for x2, y2 in verts:
        if x2 < min_x:
            min_x = x2
        if x2 > max_x:
            max_x = x2
        if y2 < min_y:
            min_y = y2
        if y2 > max_y:
            max_y = y2
        dx = x2 - x1
        dy = y2 - y1
        len2 = dx * dx + dy * dy
        ex0 = x1 if x1 < x2 else x2
        ex1 = x2 if x1 < x2 else x1
        ey0 = y1 if y1 < y2 else y2
        ey1 = y2 if y1 < y2 else y1
        edges.append((x1, y1, x2, y2, dx, dy, len2, ex0, ey0, ex1, ey1))
        x1, y1 = x2, y2
    return edges, min_x, min_y, max_x, max_y


def _fit_rigid_polygon(
    spec: _PieceSpec,
    submitted: list[tuple[float, float]],
) -> tuple[list[tuple[float, float]], float, tuple[float, float], str, float]:
    """Find best rotation+translation (no reflection, no scaling) from spec.vertices to submitted."""
    m = len(submitted)
    qx_bar = sum(p[0] for p in submitted) / m
    qy_bar = sum(p[1] for p in submitted) / m

    re = 0.0
    im = 0.0
    q_sum_sq = 0.0
    for (px, py), (qx, qy) in zip(spec.centered, submitted):
        dqx = qx - qx_bar
        dqy = qy - qy_bar
        re += px * dqx + py * dqy
        im += px * dqy - py * dqx
        q_sum_sq += dqx * dqx + dqy * dqy

    theta = math.atan2(im, re)
    cos_t = math.cos(theta)
    sin_t = math.sin(theta)

    fitted: list[tuple[float, float]] = []
    max_err = 0.0
    worst_pt = submitted[0]

    for (px, py), (qx, qy) in zip(spec.centered, submitted):
        fx = qx_bar + cos_t * px - sin_t * py
        fy = qy_bar + sin_t * px + cos_t * py
        fitted.append((fx, fy))
        err = math.hypot(qx - fx, qy - fy)
        if err > max_err:
            max_err = err
            worst_pt = (qx, qy)

    hint = ""
    if max_err > EPS:
        sub_signed = _signed_area(submitted)
        if spec.signed_area * sub_signed < 0.0:
            hint = " (possible reflection/mirror or reversed vertex winding)"
        elif spec.rms_radius > 0.0:
            sub_rms = math.sqrt(q_sum_sq / m)
            ratio = sub_rms / spec.rms_radius
            if abs(ratio - 1.0) > 1e-6:
                hint = f" (possible scale mismatch factor={ratio:.6f})"
            else:
                hint = " (vertex order shift or shape distortion)"

    return fitted, max_err, worst_pt, hint, theta


def _point_to_segment_dist2(
    px: float,
    py: float,
    ax: float,
    ay: float,
    bx: float,
    by: float,
    dx: float,
    dy: float,
    len2: float,
) -> tuple[float, float, float]:
    if len2 <= 0.0:
        ex = px - ax
        ey = py - ay
        return ex * ex + ey * ey, ax, ay
    t = ((px - ax) * dx + (py - ay) * dy) / len2
    if t <= 0.0:
        cx, cy = ax, ay
    elif t >= 1.0:
        cx, cy = bx, by
    else:
        cx = ax + t * dx
        cy = ay + t * dy
    ex = px - cx
    ey = py - cy
    return ex * ex + ey * ey, cx, cy


def _point_in_polygon(px: float, py: float, verts: list[tuple[float, float]]) -> bool:
    inside = False
    n = len(verts)
    x1, y1 = verts[n - 1]
    for x2, y2 in verts:
        if (y1 > py) != (y2 > py):
            x_int = x1 + (py - y1) * (x2 - x1) / (y2 - y1)
            if px < x_int:
                inside = not inside
        x1, y1 = x2, y2
    return inside


def _polygon_polygon_distance(a: _FittedPiece, b: _FittedPiece) -> tuple[float, tuple[float, float]]:
    edges_a = a.edges
    edges_b = b.edges
    best_d2 = math.inf
    best_loc = (0.5 * (a.min_x + b.min_x), 0.5 * (a.min_y + b.min_y))

    for ax, ay, bx, by, adx, ady, alen2, aminx, aminy, amaxx, amaxy in edges_a:
        for cx, cy, dx, dy, cdx, cdy, clen2, cminx, cminy, cmaxx, cmaxy in edges_b:
            # Edge AABB lower bound
            gap_x = cminx - amaxx
            if gap_x < 0.0:
                gap_x = aminx - cmaxx
                if gap_x < 0.0:
                    gap_x = 0.0
            gap_y = cminy - amaxy
            if gap_y < 0.0:
                gap_y = aminy - cmaxy
                if gap_y < 0.0:
                    gap_y = 0.0
            aabb_d2 = gap_x * gap_x + gap_y * gap_y
            if aabb_d2 >= best_d2:
                continue

            # Proper segment crossing check when edge AABBs overlap
            if aabb_d2 == 0.0:
                o1 = cdx * (ay - cy) - cdy * (ax - cx)
                o2 = cdx * (by - cy) - cdy * (bx - cx)
                if (o1 > 0.0 and o2 < 0.0) or (o1 < 0.0 and o2 > 0.0):
                    o3 = adx * (cy - ay) - ady * (cx - ax)
                    o4 = adx * (dy - ay) - ady * (dx - ax)
                    if (o3 > 0.0 and o4 < 0.0) or (o3 < 0.0 and o4 > 0.0):
                        t = o1 / (o1 - o2)
                        return 0.0, (ax + t * adx, ay + t * ady)

            # 4 endpoint-to-segment distances (also catches touching & collinear overlap)
            d2, wx, wy = _point_to_segment_dist2(ax, ay, cx, cy, dx, dy, cdx, cdy, clen2)
            if d2 < best_d2:
                best_d2 = d2
                best_loc = (0.5 * (ax + wx), 0.5 * (ay + wy))
                if best_d2 <= _ZERO_DIST2_TOL:
                    return 0.0, best_loc

            d2, wx, wy = _point_to_segment_dist2(bx, by, cx, cy, dx, dy, cdx, cdy, clen2)
            if d2 < best_d2:
                best_d2 = d2
                best_loc = (0.5 * (bx + wx), 0.5 * (by + wy))
                if best_d2 <= _ZERO_DIST2_TOL:
                    return 0.0, best_loc

            d2, wx, wy = _point_to_segment_dist2(cx, cy, ax, ay, bx, by, adx, ady, alen2)
            if d2 < best_d2:
                best_d2 = d2
                best_loc = (0.5 * (cx + wx), 0.5 * (cy + wy))
                if best_d2 <= _ZERO_DIST2_TOL:
                    return 0.0, best_loc

            d2, wx, wy = _point_to_segment_dist2(dx, dy, ax, ay, bx, by, adx, ady, alen2)
            if d2 < best_d2:
                best_d2 = d2
                best_loc = (0.5 * (dx + wx), 0.5 * (dy + wy))
                if best_d2 <= _ZERO_DIST2_TOL:
                    return 0.0, best_loc

    # Boundaries are strictly disjoint -> check strict containment via Jordan Curve Theorem
    a0x, a0y = a.vertices[0]
    if b.min_x <= a0x <= b.max_x and b.min_y <= a0y <= b.max_y:
        if _point_in_polygon(a0x, a0y, b.vertices):
            return 0.0, (a0x, a0y)

    b0x, b0y = b.vertices[0]
    if a.min_x <= b0x <= a.max_x and a.min_y <= b0y <= a.max_y:
        if _point_in_polygon(b0x, b0y, a.vertices):
            return 0.0, (b0x, b0y)

    return math.sqrt(best_d2), best_loc


def _polygon_circle_distance(poly: _FittedPiece, circ: _FittedPiece) -> tuple[float, tuple[float, float]]:
    cx, cy, r = circ.cx, circ.cy, circ.radius

    if poly.min_x <= cx <= poly.max_x and poly.min_y <= cy <= poly.max_y:
        if _point_in_polygon(cx, cy, poly.vertices):
            return 0.0, (cx, cy)

    best_d2 = math.inf
    best_wx = cx
    best_wy = cy
    for ax, ay, bx, by, dx, dy, len2, ex0, ey0, ex1, ey1 in poly.edges:
        gx = ex0 - cx if cx < ex0 else (cx - ex1 if cx > ex1 else 0.0)
        gy = ey0 - cy if cy < ey0 else (cy - ey1 if cy > ey1 else 0.0)
        if gx * gx + gy * gy >= best_d2:
            continue
        d2, wx, wy = _point_to_segment_dist2(cx, cy, ax, ay, bx, by, dx, dy, len2)
        if d2 < best_d2:
            best_d2 = d2
            best_wx, best_wy = wx, wy

    center_dist = math.sqrt(best_d2)
    gap = center_dist - r
    if gap <= 0.0:
        return 0.0, (best_wx, best_wy)

    # Midpoint between circle boundary and closest polygon point
    if center_dist > 0.0:
        ux = (best_wx - cx) / center_dist
        uy = (best_wy - cy) / center_dist
        cbx = cx + ux * r
        cby = cy + uy * r
        loc = (0.5 * (cbx + best_wx), 0.5 * (cby + best_wy))
    else:
        loc = (cx, cy)
    return gap, loc


def _circle_circle_distance(a: _FittedPiece, b: _FittedPiece) -> tuple[float, tuple[float, float]]:
    dx = b.cx - a.cx
    dy = b.cy - a.cy
    d = math.hypot(dx, dy)
    gap = d - (a.radius + b.radius)
    if d > 0.0:
        ux = dx / d
        uy = dy / d
        p1x = a.cx + ux * a.radius
        p1y = a.cy + uy * a.radius
        p2x = b.cx - ux * b.radius
        p2y = b.cy - uy * b.radius
        loc = (0.5 * (p1x + p2x), 0.5 * (p1y + p2y))
    else:
        loc = (a.cx, a.cy)
    return (0.0 if gap <= 0.0 else gap), loc


def _exact_pair_distance(a: _FittedPiece, b: _FittedPiece) -> tuple[float, tuple[float, float]]:
    if a.is_circle and b.is_circle:
        return _circle_circle_distance(a, b)
    if a.is_circle:
        return _polygon_circle_distance(b, a)
    if b.is_circle:
        return _polygon_circle_distance(a, b)
    return _polygon_polygon_distance(a, b)


def _aabb_distance2(a: _FittedPiece, b: _FittedPiece) -> float:
    dx = b.min_x - a.max_x
    if dx < 0.0:
        dx = a.min_x - b.max_x
        if dx < 0.0:
            dx = 0.0
    dy = b.min_y - a.max_y
    if dy < 0.0:
        dy = a.min_y - b.max_y
        if dy < 0.0:
            dy = 0.0
    return dx * dx + dy * dy


def _make_error(
    code: str,
    set_ids: list[int],
    piece_indices: list[int],
    message: str,
    location: list[float] | None = None,
) -> dict[str, Any]:
    return {
        "code": code,
        "set_ids": set_ids,
        "piece_indices": piece_indices,
        "message": message,
        "location": location,
    }


def _is_ortho90_angle(theta: float, tol_rad: float = 1e-5) -> bool:
    """Return True if theta (rad) is a multiple of 90 degrees (pi/2) within tol_rad."""
    two_pi = 2.0 * math.pi
    a = theta % two_pi
    for target in (0.0, 0.5 * math.pi, math.pi, 1.5 * math.pi, two_pi):
        if abs(a - target) <= tol_rad:
            return True
    return False


def check_solution(
    input_data: dict[str, Any],
    output_data: dict[str, Any],
    rotation_mode: str = "free",
) -> dict[str, Any]:
    """Validate a layout solution against official IT Hackathon 2026 exact vector rules.

    All-or-nothing scoring matches the official BTC web checker:
    when any violation is present (valid == False), n = 0, waste_area = fabric_area,
    and utilization = 0.0, while raw_set_count, invalid_set_ids, and errors[] are
    populated in full for debugging and UI rendering.
    """
    L, W, specs, set_area = _parse_input_specs(input_data)
    fabric_area = L * W

    errors: list[dict[str, Any]] = []
    invalid_sets: set[int] = set()
    seen_sets: set[int] = set()

    if not isinstance(output_data, dict) or not isinstance(output_data.get("placements"), list):
        errors.append(
            _make_error(
                "INVALID_SCHEMA",
                [],
                [],
                "Output JSON must be an object containing a 'placements' list.",
                None,
            )
        )
        return {
            "valid": False,
            "n": 0,
            "raw_set_count": 0,
            "invalid_set_ids": [],
            "fabric_area": fabric_area,
            "set_area": set_area,
            "waste_area": fabric_area,
            "utilization": 0.0,
            "min_clearance_mm": None,
            "max_rigid_error_mm": 0.0,
            "errors": errors,
        }

    placements = output_data["placements"]
    if len(placements) == 0:
        return {
            "valid": True,
            "n": 0,
            "raw_set_count": 0,
            "invalid_set_ids": [],
            "fabric_area": fabric_area,
            "set_area": set_area,
            "waste_area": fabric_area,
            "utilization": 0.0,
            "min_clearance_mm": None,
            "max_rigid_error_mm": 0.0,
            "errors": [],
        }

    counts_by_set: dict[int, dict[str, int]] = defaultdict(lambda: defaultdict(int))
    indices_by_set: dict[int, list[int]] = defaultdict(list)
    fitted_pieces: list[_FittedPiece] = []
    max_rigid_error = 0.0

    # 1. Structural, type, vertex count, and rigid-transform validation
    for idx, item in enumerate(placements):
        if not isinstance(item, dict):
            errors.append(
                _make_error(
                    "INVALID_SCHEMA",
                    [],
                    [idx],
                    f"Placement #{idx} must be a JSON object.",
                    None,
                )
            )
            continue

        sid = item.get("set_id")
        if not _is_strict_int(sid):
            errors.append(
                _make_error(
                    "INVALID_SCHEMA",
                    [],
                    [idx],
                    f"Placement #{idx} has non-integer set_id: {sid!r}.",
                    None,
                )
            )
            continue

        seen_sets.add(sid)
        indices_by_set[sid].append(idx)

        pid = item.get("piece_id")
        if not isinstance(pid, str) or pid not in specs:
            invalid_sets.add(sid)
            errors.append(
                _make_error(
                    "UNKNOWN_PIECE_ID",
                    [sid],
                    [idx],
                    f"Placement #{idx} (set {sid}) references unknown piece_id {pid!r}.",
                    None,
                )
            )
            continue

        spec = specs[pid]
        counts_by_set[sid][pid] += 1

        if spec.is_circle:
            if "vertices" in item and item["vertices"] is not None:
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "GEOMETRY_TYPE_MISMATCH",
                        [sid],
                        [idx],
                        f"Circle piece '{pid}' (set {sid}, idx {idx}) must not include 'vertices'.",
                        None,
                    )
                )
                continue
            center = item.get("center")
            if not isinstance(center, (list, tuple)) or len(center) != 2:
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "GEOMETRY_TYPE_MISMATCH",
                        [sid],
                        [idx],
                        f"Circle piece '{pid}' (set {sid}, idx {idx}) must provide center [x, y].",
                        None,
                    )
                )
                continue
            if not (_is_real_number(center[0]) and _is_real_number(center[1])):
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "INVALID_COORDINATES",
                        [sid],
                        [idx],
                        f"Circle piece '{pid}' (set {sid}, idx {idx}) has non-finite center coordinates.",
                        None,
                    )
                )
                continue

            cx = float(center[0])
            cy = float(center[1])
            r = spec.radius
            fitted_pieces.append(
                _FittedPiece(
                    placement_idx=idx,
                    set_id=sid,
                    piece_id=pid,
                    is_circle=True,
                    cx=cx,
                    cy=cy,
                    radius=r,
                    vertices=[],
                    edges=[],
                    min_x=cx - r,
                    min_y=cy - r,
                    max_x=cx + r,
                    max_y=cy + r,
                )
            )
        else:
            if "center" in item and item["center"] is not None:
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "GEOMETRY_TYPE_MISMATCH",
                        [sid],
                        [idx],
                        f"Polygon piece '{pid}' (set {sid}, idx {idx}) must not include 'center'.",
                        None,
                    )
                )
                continue
            raw_verts = item.get("vertices")
            if not isinstance(raw_verts, list):
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "GEOMETRY_TYPE_MISMATCH",
                        [sid],
                        [idx],
                        f"Polygon piece '{pid}' (set {sid}, idx {idx}) must provide 'vertices' list.",
                        None,
                    )
                )
                continue
            if len(raw_verts) != len(spec.vertices):
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "VERTEX_COUNT_MISMATCH",
                        [sid],
                        [idx],
                        f"Polygon '{pid}' (set {sid}, idx {idx}) has {len(raw_verts)} vertices, expected {len(spec.vertices)}.",
                        None,
                    )
                )
                continue

            coords_ok = True
            submitted: list[tuple[float, float]] = []
            for pt in raw_verts:
                if not isinstance(pt, (list, tuple)) or len(pt) != 2:
                    coords_ok = False
                    break
                if not (_is_real_number(pt[0]) and _is_real_number(pt[1])):
                    coords_ok = False
                    break
                submitted.append((float(pt[0]), float(pt[1])))
            if not coords_ok:
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "INVALID_COORDINATES",
                        [sid],
                        [idx],
                        f"Polygon '{pid}' (set {sid}, idx {idx}) contains invalid or non-finite coordinates.",
                        None,
                    )
                )
                continue

            fitted_verts, rigid_err, worst_pt, hint, fitted_theta = _fit_rigid_polygon(spec, submitted)
            if rigid_err > max_rigid_error:
                max_rigid_error = rigid_err
            if rigid_err > EPS:
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "RIGID_TRANSFORM_VIOLATION",
                        [sid],
                        [idx],
                        f"Polygon '{pid}' (set {sid}, idx {idx}) max vertex error {rigid_err:.9f} mm > {EPS:g} mm{hint}.",
                        [worst_pt[0], worst_pt[1]],
                    )
                )
            if rotation_mode == "ortho90" and not _is_ortho90_angle(fitted_theta):
                deg = math.degrees(fitted_theta) % 360.0
                invalid_sets.add(sid)
                errors.append(
                    _make_error(
                        "ROTATION_POLICY_VIOLATION",
                        [sid],
                        [idx],
                        f"Polygon '{pid}' (set {sid}, idx {idx}) angle {deg:.4f} deg violates ortho90 policy {{0,90,180,270}}.",
                        [fitted_verts[0][0], fitted_verts[0][1]],
                    )
                )

            edges, min_x, min_y, max_x, max_y = _build_edges(fitted_verts)
            fitted_pieces.append(
                _FittedPiece(
                    placement_idx=idx,
                    set_id=sid,
                    piece_id=pid,
                    is_circle=False,
                    cx=0.0,
                    cy=0.0,
                    radius=0.0,
                    vertices=fitted_verts,
                    edges=edges,
                    min_x=min_x,
                    min_y=min_y,
                    max_x=max_x,
                    max_y=max_y,
                )
            )

    # 2. Complete-set validation per set_id
    for sid in sorted(seen_sets):
        mismatches: list[str] = []
        for pid, spec in specs.items():
            got = counts_by_set[sid].get(pid, 0)
            if got != spec.quantity:
                mismatches.append(f"{pid}: got {got}, expected {spec.quantity}")
        if mismatches:
            invalid_sets.add(sid)
            errors.append(
                _make_error(
                    "INCOMPLETE_SET",
                    [sid],
                    indices_by_set[sid],
                    f"Set {sid} is incomplete ({'; '.join(mismatches)}).",
                    None,
                )
            )

    # 3. Fabric bounds validation on exact fitted geometry
    for fp in fitted_pieces:
        if fp.is_circle:
            worst_excess = 0.0
            worst_loc: list[float] | None = None
            if fp.cx - fp.radius < -EPS:
                ex = -(fp.cx - fp.radius)
                if ex > worst_excess:
                    worst_excess = ex
                    worst_loc = [fp.cx - fp.radius, fp.cy]
            if fp.cx + fp.radius > L + EPS:
                ex = (fp.cx + fp.radius) - L
                if ex > worst_excess:
                    worst_excess = ex
                    worst_loc = [fp.cx + fp.radius, fp.cy]
            if fp.cy - fp.radius < -EPS:
                ex = -(fp.cy - fp.radius)
                if ex > worst_excess:
                    worst_excess = ex
                    worst_loc = [fp.cx, fp.cy - fp.radius]
            if fp.cy + fp.radius > W + EPS:
                ex = (fp.cy + fp.radius) - W
                if ex > worst_excess:
                    worst_excess = ex
                    worst_loc = [fp.cx, fp.cy + fp.radius]
            if worst_loc is not None:
                invalid_sets.add(fp.set_id)
                errors.append(
                    _make_error(
                        "OUT_OF_BOUNDS",
                        [fp.set_id],
                        [fp.placement_idx],
                        f"Circle '{fp.piece_id}' (set {fp.set_id}, idx {fp.placement_idx}) exceeds fabric [0,{L:g}]x[0,{W:g}] by {worst_excess:.6f} mm.",
                        worst_loc,
                    )
                )
        else:
            if fp.min_x < -EPS or fp.max_x > L + EPS or fp.min_y < -EPS or fp.max_y > W + EPS:
                worst_excess = 0.0
                worst_loc = None
                for vx, vy in fp.vertices:
                    ex = max(0.0, -vx, vx - L, -vy, vy - W)
                    if ex > EPS and ex > worst_excess:
                        worst_excess = ex
                        worst_loc = [vx, vy]
                if worst_loc is not None:
                    invalid_sets.add(fp.set_id)
                    errors.append(
                        _make_error(
                            "OUT_OF_BOUNDS",
                            [fp.set_id],
                            [fp.placement_idx],
                            f"Polygon '{fp.piece_id}' (set {fp.set_id}, idx {fp.placement_idx}) exceeds fabric [0,{L:g}]x[0,{W:g}] by {worst_excess:.6f} mm.",
                            worst_loc,
                        )
                    )

    # 4. Pairwise exact kerf clearance (g = 1.0 mm, tolerance eps = 1e-6 mm)
    # Uses X-sorted AABB Sweep-and-Prune broad-phase with dynamic pruning bound.
    min_clearance: float | None = None
    clearance_errors: list[dict[str, Any]] = []

    if len(fitted_pieces) >= 2:
        ordered = sorted(fitted_pieces, key=lambda p: (p.min_x, p.placement_idx))
        num = len(ordered)

        # Seed global_min_dist with closest X-adjacent pair to tighten sweep bound immediately
        seed_idx = 0
        seed_aabb2 = math.inf
        for k in range(num - 1):
            d2 = _aabb_distance2(ordered[k], ordered[k + 1])
            if d2 < seed_aabb2:
                seed_aabb2 = d2
                seed_idx = k
                if d2 == 0.0:
                    break
        seed_dist, _ = _exact_pair_distance(ordered[seed_idx], ordered[seed_idx + 1])
        global_min_dist = seed_dist
        limit = KERF_GAP if global_min_dist < KERF_GAP else global_min_dist

        for i in range(num):
            a = ordered[i]
            a_max_x = a.max_x
            a_min_y = a.min_y
            a_max_y = a.max_y
            for j in range(i + 1, num):
                b = ordered[j]
                dx = b.min_x - a_max_x
                if dx > limit + 1e-12:
                    break
                if dx < 0.0:
                    dx = 0.0
                dy = b.min_y - a_max_y
                if dy < 0.0:
                    dy = a_min_y - b.max_y
                    if dy < 0.0:
                        dy = 0.0
                if dy > limit + 1e-12:
                    continue
                if dx * dx + dy * dy > (limit + 1e-12) * (limit + 1e-12):
                    continue

                dist, loc = _exact_pair_distance(a, b)
                if dist < global_min_dist:
                    global_min_dist = dist
                    limit = KERF_GAP if global_min_dist < KERF_GAP else global_min_dist

                if dist < MIN_CLEARANCE:
                    if a.placement_idx <= b.placement_idx:
                        p_indices = [a.placement_idx, b.placement_idx]
                        s_ids = [a.set_id] if a.set_id == b.set_id else sorted([a.set_id, b.set_id])
                    else:
                        p_indices = [b.placement_idx, a.placement_idx]
                        s_ids = [a.set_id] if a.set_id == b.set_id else sorted([a.set_id, b.set_id])
                    invalid_sets.add(a.set_id)
                    invalid_sets.add(b.set_id)
                    clearance_errors.append(
                        _make_error(
                            "CLEARANCE_VIOLATION",
                            s_ids,
                            p_indices,
                            f"Distance {dist:.6f} mm < {KERF_GAP:.1f} mm",
                            [loc[0], loc[1]],
                        )
                    )

        clearance_errors.sort(key=lambda e: (e["piece_indices"][0], e["piece_indices"][1]))
        errors.extend(clearance_errors)
        min_clearance = global_min_dist

    valid = len(errors) == 0
    raw_set_count = len(seen_sets)
    invalid_set_ids = sorted(invalid_sets)

    # All-or-nothing scoring (verified against official BTC web checker)
    if valid:
        n_valid = raw_set_count
        waste_area = fabric_area - n_valid * set_area
        utilization = (n_valid * set_area) / fabric_area if fabric_area > 0.0 else 0.0
    else:
        n_valid = 0
        waste_area = fabric_area
        utilization = 0.0

    return {
        "valid": valid,
        "n": n_valid,
        "raw_set_count": raw_set_count,
        "invalid_set_ids": invalid_set_ids,
        "fabric_area": fabric_area,
        "set_area": set_area,
        "waste_area": waste_area,
        "utilization": utilization,
        "min_clearance_mm": min_clearance,
        "max_rigid_error_mm": max_rigid_error,
        "errors": errors,
    }


def _main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(
        description="Exact vector checker for IT Hackathon 2026 fabric cutting layouts."
    )
    parser.add_argument("--input", required=True, help="Path to problem input JSON.")
    parser.add_argument("--output", required=True, help="Path to solver output JSON.")
    parser.add_argument("--json", action="store_true", dest="as_json", help="Print result as JSON.")
    parser.add_argument(
        "--rotation-mode",
        choices=["free", "ortho90"],
        default="free",
        help="Rotation policy to enforce: free (continuous 0..360 deg) or ortho90 ({0,90,180,270} deg).",
    )
    args = parser.parse_args(argv)

    with open(args.input, "r", encoding="utf-8") as f:
        input_data = json.load(f)
    with open(args.output, "r", encoding="utf-8") as f:
        output_data = json.load(f)

    result = check_solution(input_data, output_data, rotation_mode=args.rotation_mode)

    if args.as_json:
        print(json.dumps(result, ensure_ascii=False, indent=2))
    else:
        status = "VALID" if result["valid"] else "INVALID"
        print(f"Status       : {status}")
        print(f"Sets (n)     : {result['n']} (raw={result['raw_set_count']})")
        print(f"Waste Area   : {result['waste_area']:.3f} mm^2")
        print(f"Utilization  : {result['utilization'] * 100.0:.4f}%")
        mc = result["min_clearance_mm"]
        print(f"Min Clearance: {'N/A' if mc is None else f'{mc:.6f} mm'}")
        print(f"Max Rigid Err: {result['max_rigid_error_mm']:.9f} mm")
        if result["errors"]:
            print(f"Errors ({len(result['errors'])}):")
            for err in result["errors"][:20]:
                print(f"  - [{err['code']}] sets={err['set_ids']} idx={err['piece_indices']}: {err['message']}")
            if len(result["errors"]) > 20:
                print(f"  ... and {len(result['errors']) - 20} more errors.")

    return 0 if result["valid"] else 1


if __name__ == "__main__":
    sys.exit(_main())
