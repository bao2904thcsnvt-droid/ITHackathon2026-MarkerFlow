"""
Exact 2D computational geometry utilities for MarkerFlow Studio.
Coordinate system: origin (0, 0) at bottom-left, +x right [0, L], +y up [0, W].
All lengths in millimetres (mm), areas in mm^2.
"""

from __future__ import annotations

import math
from typing import Any, Dict, List, Optional, Sequence, Tuple

import numpy as np


EPS = 1e-9


def is_circle_piece(piece: Dict[str, Any]) -> bool:
    return "radius" in piece and piece["radius"] is not None


def polygon_signed_area(vertices: Sequence[Sequence[float]]) -> float:
    n = len(vertices)
    if n < 3:
        return 0.0
    pts = np.asarray(vertices, dtype=np.float64)
    x = pts[:, 0]
    y = pts[:, 1]
    return 0.5 * float(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y))


def polygon_area(vertices: Sequence[Sequence[float]]) -> float:
    return abs(polygon_signed_area(vertices))


def circle_area(radius: float) -> float:
    return math.pi * float(radius) * float(radius)


def piece_area(piece: Dict[str, Any]) -> float:
    if is_circle_piece(piece):
        return circle_area(float(piece["radius"]))
    return polygon_area(piece["vertices"])


def polygon_centroid(vertices: Sequence[Sequence[float]]) -> Tuple[float, float]:
    pts = np.asarray(vertices, dtype=np.float64)
    n = len(pts)
    if n == 0:
        return (0.0, 0.0)
    if n < 3:
        return (float(np.mean(pts[:, 0])), float(np.mean(pts[:, 1])))
    x = pts[:, 0]
    y = pts[:, 1]
    x_next = np.roll(x, -1)
    y_next = np.roll(y, -1)
    cross = x * y_next - x_next * y
    signed_a = 0.5 * float(np.sum(cross))
    if abs(signed_a) < EPS:
        return (float(np.mean(x)), float(np.mean(y)))
    cx = float(np.sum((x + x_next) * cross)) / (6.0 * signed_a)
    cy = float(np.sum((y + y_next) * cross)) / (6.0 * signed_a)
    return (cx, cy)


def polygon_is_concave(vertices: Sequence[Sequence[float]]) -> bool:
    pts = np.asarray(vertices, dtype=np.float64)
    n = len(pts)
    if n < 4:
        return False
    prev_pts = np.roll(pts, 1, axis=0)
    next_pts = np.roll(pts, -1, axis=0)
    v1 = pts - prev_pts
    v2 = next_pts - pts
    cross = v1[:, 0] * v2[:, 1] - v1[:, 1] * v2[:, 0]
    pos = np.any(cross > 1e-6)
    neg = np.any(cross < -1e-6)
    return bool(pos and neg)


def polygon_bbox(vertices: Sequence[Sequence[float]]) -> Tuple[float, float, float, float]:
    pts = np.asarray(vertices, dtype=np.float64)
    return (
        float(np.min(pts[:, 0])),
        float(np.min(pts[:, 1])),
        float(np.max(pts[:, 0])),
        float(np.max(pts[:, 1])),
    )


def circle_bbox(center: Sequence[float], radius: float) -> Tuple[float, float, float, float]:
    cx, cy = float(center[0]), float(center[1])
    r = float(radius)
    return (cx - r, cy - r, cx + r, cy + r)


def rotate_translate_vertices(
    vertices: np.ndarray,
    angle_rad: float,
    tx: float = 0.0,
    ty: float = 0.0,
) -> np.ndarray:
    c = math.cos(angle_rad)
    s = math.sin(angle_rad)
    rot = np.array([[c, -s], [s, c]], dtype=np.float64)
    out = vertices @ rot.T
    out[:, 0] += tx
    out[:, 1] += ty
    return out


def compute_obb_angle(vertices: Sequence[Sequence[float]]) -> float:
    """Estimate orientation angle (radians) that aligns the longest edge horizontally."""
    pts = np.asarray(vertices, dtype=np.float64)
    if len(pts) < 2:
        return 0.0
    # Compute convex hull-like PCA principal axis for smooth garment curves
    centered = pts - np.mean(pts, axis=0)
    cov = centered.T @ centered
    eigvals, eigvecs = np.linalg.eigh(cov)
    principal = eigvecs[:, int(np.argmax(eigvals))]
    return -math.atan2(float(principal[1]), float(principal[0]))


def rigid_transform_error(
    src_vertices: np.ndarray,
    dst_vertices: np.ndarray,
) -> Tuple[float, float, bool]:
    """
    Verify dst_vertices is a proper rigid transformation (rotation + translation, NO flip)
    of src_vertices.
    Returns (max_error_mm, angle_rad, looks_flipped).
    """
    n = len(src_vertices)
    if len(dst_vertices) != n or n < 3:
        return (float("inf"), 0.0, False)

    c_src = np.mean(src_vertices, axis=0)
    c_dst = np.mean(dst_vertices, axis=0)
    X = src_vertices - c_src
    Y = dst_vertices - c_dst

    def _best_proper_error(Y_cand: np.ndarray) -> Tuple[float, float]:
        # Exact BTC rigid-fit formula: vertex-mean centering + complex-number angle atan2(cross, dot)
        dot = float(np.sum(X[:, 0] * Y_cand[:, 0] + X[:, 1] * Y_cand[:, 1]))
        cross = float(np.sum(X[:, 0] * Y_cand[:, 1] - X[:, 1] * Y_cand[:, 0]))
        theta = math.atan2(cross, dot)
        c, s = math.cos(theta), math.sin(theta)
        pred_x = X[:, 0] * c - X[:, 1] * s
        pred_y = X[:, 0] * s + X[:, 1] * c
        err = np.hypot(pred_x - Y_cand[:, 0], pred_y - Y_cand[:, 1])
        return float(np.max(err)), theta

    # BUG-18: no cyclic-shift matching. The official rule requires the output vertices in the
    # same order as the input, so a rotated start vertex is a rigid-transform violation.
    best_err, best_theta = _best_proper_error(Y)

    looks_flipped = False
    if best_err > 1e-6:
        # Check if reflection gives near-zero error (proves flip violation!)
        Y_rev = Y[::-1]
        # Reflect X across x-axis -> X_ref
        X_ref = X.copy()
        X_ref[:, 1] = -X_ref[:, 1]
        for cand in (Y, Y_rev):
            dot = float(np.sum(X_ref[:, 0] * cand[:, 0] + X_ref[:, 1] * cand[:, 1]))
            cross = float(np.sum(X_ref[:, 0] * cand[:, 1] - X_ref[:, 1] * cand[:, 0]))
            theta = math.atan2(cross, dot)
            c, s = math.cos(theta), math.sin(theta)
            pred_x = X_ref[:, 0] * c - X_ref[:, 1] * s
            pred_y = X_ref[:, 0] * s + X_ref[:, 1] * c
            ref_err = float(np.max(np.hypot(pred_x - cand[:, 0], pred_y - cand[:, 1])))
            if ref_err < 1e-3:
                looks_flipped = True
                break

    return (best_err, best_theta, looks_flipped)


def point_in_polygon(px: float, py: float, poly: np.ndarray) -> bool:
    """Ray-casting point-in-polygon test."""
    x = poly[:, 0]
    y = poly[:, 1]
    x2 = np.roll(x, -1)
    y2 = np.roll(y, -1)
    cond = (y > py) != (y2 > py)
    if not np.any(cond):
        return False
    x_intersect = x[cond] + (py - y[cond]) * (x2[cond] - x[cond]) / (y2[cond] - y[cond])
    return bool(np.sum(px < x_intersect) % 2 == 1)


def _point_to_segments_closest(
    px: float,
    py: float,
    a: np.ndarray,
    b: np.ndarray,
) -> Tuple[float, Tuple[float, float]]:
    ab = b - a
    ap_x = px - a[:, 0]
    ap_y = py - a[:, 1]
    ab_len2 = ab[:, 0] ** 2 + ab[:, 1] ** 2
    t = np.where(ab_len2 > EPS, (ap_x * ab[:, 0] + ap_y * ab[:, 1]) / np.maximum(ab_len2, EPS), 0.0)
    t = np.clip(t, 0.0, 1.0)
    cx = a[:, 0] + t * ab[:, 0]
    cy = a[:, 1] + t * ab[:, 1]
    d2 = (px - cx) ** 2 + (py - cy) ** 2
    idx = int(np.argmin(d2))
    return (math.sqrt(float(d2[idx])), (float(cx[idx]), float(cy[idx])))


def circle_circle_distance(
    c1: Tuple[float, float],
    r1: float,
    c2: Tuple[float, float],
    r2: float,
) -> Tuple[float, Tuple[float, float], Tuple[float, float]]:
    dx = c2[0] - c1[0]
    dy = c2[1] - c1[1]
    center_d = math.hypot(dx, dy)
    gap = center_d - (r1 + r2)
    if center_d < EPS:
        return (gap, c1, c2)
    ux, uy = dx / center_d, dy / center_d
    p1 = (c1[0] + ux * r1, c1[1] + uy * r1)
    p2 = (c2[0] - ux * r2, c2[1] - uy * r2)
    return (gap, p1, p2)


def circle_polygon_distance(
    center: Tuple[float, float],
    radius: float,
    poly: np.ndarray,
) -> Tuple[float, Tuple[float, float], Tuple[float, float]]:
    """
    Exact signed/unsigned clearance between circle and simple polygon.
    Returns (gap_mm, pt_on_circle, pt_on_poly). gap_mm <= 0 means overlap/touch.
    """
    cx, cy = center
    a = poly
    b = np.roll(poly, -1, axis=0)
    edge_d, pt_poly = _point_to_segments_closest(cx, cy, a, b)

    if point_in_polygon(cx, cy, poly):
        return (-radius - edge_d, (cx, cy), pt_poly)

    gap = edge_d - radius
    dx = pt_poly[0] - cx
    dy = pt_poly[1] - cy
    norm = math.hypot(dx, dy)
    if norm < EPS:
        pt_circ = (cx, cy)
    else:
        pt_circ = (cx + dx / norm * radius, cy + dy / norm * radius)
    return (gap, pt_circ, pt_poly)


def _segments_intersect_any(
    a1: np.ndarray,
    a2: np.ndarray,
    b1: np.ndarray,
    b2: np.ndarray,
) -> Optional[Tuple[float, float]]:
    """
    Vectorized exact segment-segment intersection test between edge sets A (M) and B (N).
    Returns an intersection point (x, y) if any pair intersects/touches, else None.
    """
    # Broadcast A: (M, 1), B: (1, N)
    ax1 = a1[:, 0:1]
    ay1 = a1[:, 1:2]
    ax2 = a2[:, 0:1]
    ay2 = a2[:, 1:2]

    bx1 = b1[None, :, 0]
    by1 = b1[None, :, 1]
    bx2 = b2[None, :, 0]
    by2 = b2[None, :, 1]

    # Quick edge-AABB overlap filter
    overlap_x = (np.maximum(ax1, ax2) >= np.minimum(bx1, bx2) - EPS) & (
        np.maximum(bx1, bx2) >= np.minimum(ax1, ax2) - EPS
    )
    overlap_y = (np.maximum(ay1, ay2) >= np.minimum(by1, by2) - EPS) & (
        np.maximum(by1, by2) >= np.minimum(ay1, ay2) - EPS
    )
    cand = overlap_x & overlap_y
    if not np.any(cand):
        return None

    ii, jj = np.nonzero(cand)
    p1 = a1[ii]
    p2 = a2[ii]
    q1 = b1[jj]
    q2 = b2[jj]

    r = p2 - p1
    s = q2 - q1
    qp = q1 - p1

    rxs = r[:, 0] * s[:, 1] - r[:, 1] * s[:, 0]
    qpxr = qp[:, 0] * r[:, 1] - qp[:, 1] * r[:, 0]

    # Non-parallel proper/touching intersection
    non_par = np.abs(rxs) > 1e-12
    if np.any(non_par):
        rxs_np = rxs[non_par]
        qp_np = qp[non_par]
        s_np = s[non_par]
        r_np = r[non_par]
        t = (qp_np[:, 0] * s_np[:, 1] - qp_np[:, 1] * s_np[:, 0]) / rxs_np
        u = (qp_np[:, 0] * r_np[:, 1] - qp_np[:, 1] * r_np[:, 0]) / rxs_np
        hit = (t >= -1e-9) & (t <= 1.0 + 1e-9) & (u >= -1e-9) & (u <= 1.0 + 1e-9)
        if np.any(hit):
            k = int(np.nonzero(hit)[0][0])
            pt = p1[non_par][k] + t[k] * r_np[k]
            return (float(pt[0]), float(pt[1]))

    # Collinear overlapping check
    col = (~non_par) & (np.abs(qpxr) <= 1e-9)
    if np.any(col):
        k = int(np.nonzero(col)[0][0])
        # Since edge AABBs already overlapped and segments are collinear, they touch/overlap
        pt = 0.5 * (np.maximum(np.minimum(p1[k], p2[k]), np.minimum(q1[k], q2[k])) +
                    np.minimum(np.maximum(p1[k], p2[k]), np.maximum(q1[k], q2[k])))
        return (float(pt[0]), float(pt[1]))

    return None


def polygon_polygon_distance(
    poly_a: np.ndarray,
    poly_b: np.ndarray,
) -> Tuple[float, Tuple[float, float], Tuple[float, float]]:
    """
    Exact Euclidean distance between two simple polygons A and B.
    Returns (dist_mm, pt_on_a, pt_on_b). dist_mm <= 0.0 means overlapping/touching.
    """
    a1 = poly_a
    a2 = np.roll(poly_a, -1, axis=0)
    b1 = poly_b
    b2 = np.roll(poly_b, -1, axis=0)

    # 1. Edge intersection check
    inter = _segments_intersect_any(a1, a2, b1, b2)
    if inter is not None:
        return (0.0, inter, inter)

    # 2. Containment check (if edges don't intersect, either one vertex is inside the other or disjoint)
    if point_in_polygon(float(poly_a[0, 0]), float(poly_a[0, 1]), poly_b):
        pt = (float(poly_a[0, 0]), float(poly_a[0, 1]))
        return (-1.0, pt, pt)
    if point_in_polygon(float(poly_b[0, 0]), float(poly_b[0, 1]), poly_a):
        pt = (float(poly_b[0, 0]), float(poly_b[0, 1]))
        return (-1.0, pt, pt)

    # 3. Minimum distance between vertices of A and edges of B, and vertices of B and edges of A
    # Vectorized: P (M, 1, 2) against edges (1, N, 2)
    def _verts_to_edges(P: np.ndarray, E1: np.ndarray, E2: np.ndarray) -> Tuple[float, Tuple[float, float], Tuple[float, float]]:
        dE = E2 - E1  # (N, 2)
        len2 = dE[:, 0] ** 2 + dE[:, 1] ** 2  # (N,)
        ap_x = P[:, 0:1] - E1[None, :, 0]  # (M, N)
        ap_y = P[:, 1:2] - E1[None, :, 1]
        t = (ap_x * dE[None, :, 0] + ap_y * dE[None, :, 1]) / np.maximum(len2[None, :], EPS)
        t = np.clip(t, 0.0, 1.0)
        cx = E1[None, :, 0] + t * dE[None, :, 0]
        cy = E1[None, :, 1] + t * dE[None, :, 1]
        d2 = (P[:, 0:1] - cx) ** 2 + (P[:, 1:2] - cy) ** 2
        flat_idx = int(np.argmin(d2))
        m_idx, n_idx = divmod(flat_idx, E1.shape[0])
        return (
            math.sqrt(float(d2[m_idx, n_idx])),
            (float(P[m_idx, 0]), float(P[m_idx, 1])),
            (float(cx[m_idx, n_idx]), float(cy[m_idx, n_idx])),
        )

    d_ab, pa1, pb1 = _verts_to_edges(poly_a, b1, b2)
    d_ba, pb2, pa2 = _verts_to_edges(poly_b, a1, a2)
    if d_ab <= d_ba:
        return (d_ab, pa1, pb1)
    return (d_ba, pa2, pb2)


def aabb_distance(
    b1: Tuple[float, float, float, float],
    b2: Tuple[float, float, float, float],
) -> float:
    dx = max(0.0, b1[0] - b2[2], b2[0] - b1[2])
    dy = max(0.0, b1[1] - b2[3], b2[1] - b1[3])
    return math.hypot(dx, dy)


def _polygon_fits_sheet(verts: List[List[float]], L: float, W: float) -> bool:
    """True if some rotation (0.25 deg steps) puts the polygon's bounding box inside L x W."""
    xmin, ymin, xmax, ymax = polygon_bbox(verts)
    w, h = xmax - xmin, ymax - ymin
    if (w <= L and h <= W) or (h <= L and w <= W):
        return True
    pts = [(float(v[0]), float(v[1])) for v in verts]
    for k in range(720):
        a = k * math.pi / 720.0
        c, s = math.cos(a), math.sin(a)
        xs = [x * c - y * s for x, y in pts]
        ys = [x * s + y * c for x, y in pts]
        if max(xs) - min(xs) <= L + 1e-6 and max(ys) - min(ys) <= W + 1e-6:
            return True
    return False


def summarize_input(input_data: Dict[str, Any]) -> Dict[str, Any]:
    """Compute piece summaries, set area, and theoretical upper bound n_max."""
    L = float(input_data["L"])
    W = float(input_data["W"])
    fabric_area = L * W
    piece_summaries: List[Dict[str, Any]] = []
    set_area = 0.0
    total_pieces_per_set = 0
    has_circles = False
    has_concave = False
    any_piece_too_big = False

    for p in input_data.get("pieces", []):
        qty = int(p.get("quantity", 1))
        total_pieces_per_set += qty
        if is_circle_piece(p):
            has_circles = True
            r = float(p["radius"])
            if 2.0 * r > min(L, W) + 1e-6:
                any_piece_too_big = True
            area = circle_area(r)
            set_area += area * qty
            piece_summaries.append({
                "id": str(p["id"]),
                "quantity": qty,
                "kind": "circle",
                "radius": r,
                "vertex_count": 0,
                "is_concave": False,
                "area": round(area, 4),
                "width": round(2.0 * r, 3),
                "height": round(2.0 * r, 3),
            })
        else:
            verts = p["vertices"]
            area = polygon_area(verts)
            concave = polygon_is_concave(verts)
            if concave:
                has_concave = True
            xmin, ymin, xmax, ymax = polygon_bbox(verts)
            if not _polygon_fits_sheet(verts, L, W):
                any_piece_too_big = True
            set_area += area * qty
            piece_summaries.append({
                "id": str(p["id"]),
                "quantity": qty,
                "kind": "polygon",
                "radius": None,
                "vertex_count": len(verts),
                "is_concave": concave,
                "area": round(area, 4),
                "width": round(xmax - xmin, 3),
                "height": round(ymax - ymin, 3),
                "vertices": verts,
            })

    # BUG-15: a piece that cannot fit the sheet at any rotation makes every set impossible.
    n_max = int(fabric_area // set_area) if set_area > EPS and not any_piece_too_big else 0
    return {
        "L": L,
        "W": W,
        "fabric_area": round(fabric_area, 4),
        "set_area": round(set_area, 4),
        "n_max": n_max,
        "piece_types": len(piece_summaries),
        "total_pieces_per_set": total_pieces_per_set,
        "has_circles": has_circles,
        "has_concave": has_concave,
        "pieces": piece_summaries,
    }
