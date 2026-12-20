#!/usr/bin/env python3
"""Generate and validate the 25-case Synthetic Edge-Case Suite (`tests/synthetic/`).

Covers hidden specification edge cases absent from the 1000 garment-only `train/`
files: circles, mixed circle+polygon, deep concave pockets (L/U/T/star/comb/crescent),
256-vertex polygons, heavy collinear vertices, chiral pairs, n=0 impossible sets,
n>100 micro pieces, 30-type/40-piece upper limits, tight kerf boundaries, and
non-standard fabric dimensions.
"""

from __future__ import annotations

import json
import math
import pathlib
import sys
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

SYNTHETIC_DIR = pathlib.Path(__file__).resolve().parent / "synthetic"


def r6(v: float) -> float:
    return round(float(v), 6)


def signed_area(verts: list[list[float]]) -> float:
    n = len(verts)
    s = 0.0
    for i in range(n):
        x1, y1 = verts[i]
        x2, y2 = verts[(i + 1) % n]
        s += x1 * y2 - x2 * y1
    return 0.5 * s


def ensure_ccw(verts: list[tuple[float, float]]) -> list[list[float]]:
    pts = [[r6(x), r6(y)] for x, y in verts]
    if signed_area(pts) < 0.0:
        pts.reverse()
    return pts


def rect(w: float, h: float) -> list[list[float]]:
    return [[0.0, 0.0], [r6(w), 0.0], [r6(w), r6(h)], [0.0, r6(h)]]


def regular_polygon(n: int, radius: float, phase: float = 0.0) -> list[list[float]]:
    pts = []
    for k in range(n):
        ang = phase + 2.0 * math.pi * k / n
        pts.append((radius * math.cos(ang), radius * math.sin(ang)))
    min_x = min(p[0] for p in pts)
    min_y = min(p[1] for p in pts)
    return ensure_ccw([(p[0] - min_x, p[1] - min_y) for p in pts])


def wavy_polygon(n: int, r_base: float, amp1: float, k1: int, amp2: float = 0.0, k2: int = 1) -> list[list[float]]:
    pts = []
    for i in range(n):
        ang = 2.0 * math.pi * i / n
        rad = r_base + amp1 * math.cos(k1 * ang) + amp2 * math.sin(k2 * ang)
        pts.append((rad * math.cos(ang), rad * math.sin(ang)))
    min_x = min(p[0] for p in pts)
    min_y = min(p[1] for p in pts)
    return ensure_ccw([(p[0] - min_x, p[1] - min_y) for p in pts])


def star_polygon(points_n: int, r_outer: float, r_inner: float) -> list[list[float]]:
    pts = []
    total = 2 * points_n
    for i in range(total):
        ang = 2.0 * math.pi * i / total
        rad = r_outer if i % 2 == 0 else r_inner
        pts.append((rad * math.cos(ang), rad * math.sin(ang)))
    min_x = min(p[0] for p in pts)
    min_y = min(p[1] for p in pts)
    return ensure_ccw([(p[0] - min_x, p[1] - min_y) for p in pts])


def c_crescent_polygon(r_outer: float, r_inner: float, gap_deg: float, arc_steps: int = 36) -> list[list[float]]:
    """Simple concave C-arc with opening centered at angle 0 (pointing right)."""
    start_ang = math.radians(gap_deg * 0.5)
    end_ang = 2.0 * math.pi - start_ang
    pts: list[tuple[float, float]] = []
    for i in range(arc_steps + 1):
        a = start_ang + (end_ang - start_ang) * (i / arc_steps)
        pts.append((r_outer * math.cos(a), r_outer * math.sin(a)))
    for i in range(arc_steps, -1, -1):
        a = start_ang + (end_ang - start_ang) * (i / arc_steps)
        pts.append((r_inner * math.cos(a), r_inner * math.sin(a)))
    min_x = min(p[0] for p in pts)
    min_y = min(p[1] for p in pts)
    return ensure_ccw([(p[0] - min_x, p[1] - min_y) for p in pts])


def subdivide_edges(verts: list[list[float]], extra_per_edge: int) -> list[list[float]]:
    out: list[list[float]] = []
    n = len(verts)
    for i in range(n):
        x1, y1 = verts[i]
        x2, y2 = verts[(i + 1) % n]
        out.append([r6(x1), r6(y1)])
        for k in range(1, extra_per_edge + 1):
            t = k / (extra_per_edge + 1)
            out.append([r6(x1 + t * (x2 - x1)), r6(y1 + t * (y2 - y1))])
    return out


def mirror_x(verts: list[list[float]]) -> list[list[float]]:
    max_x = max(p[0] for p in verts)
    mirrored = [(max_x - x, y) for x, y in verts]
    return ensure_ccw(mirrored)


def _seg_intersect_strict_or_touch(a: list[float], b: list[float], c: list[float], d: list[float]) -> bool:
    def cross(u: list[float], v: list[float], w: list[float]) -> float:
        return (v[0] - u[0]) * (w[1] - u[1]) - (v[1] - u[1]) * (w[0] - u[0])

    def on_seg(u: list[float], v: list[float], p: list[float]) -> bool:
        return (
            min(u[0], v[0]) - 1e-9 <= p[0] <= max(u[0], v[0]) + 1e-9
            and min(u[1], v[1]) - 1e-9 <= p[1] <= max(u[1], v[1]) + 1e-9
        )

    d1 = cross(c, d, a)
    d2 = cross(c, d, b)
    d3 = cross(a, b, c)
    d4 = cross(a, b, d)
    if ((d1 > 1e-12 and d2 < -1e-12) or (d1 < -1e-12 and d2 > 1e-12)) and (
        (d3 > 1e-12 and d4 < -1e-12) or (d3 < -1e-12 and d4 > 1e-12)
    ):
        return True
    if abs(d1) <= 1e-12 and on_seg(c, d, a):
        return True
    if abs(d2) <= 1e-12 and on_seg(c, d, b):
        return True
    if abs(d3) <= 1e-12 and on_seg(a, b, c):
        return True
    if abs(d4) <= 1e-12 and on_seg(a, b, d):
        return True
    return False


def validate_input_case(name: str, data: dict[str, Any]) -> dict[str, Any]:
    L, W = data["L"], data["W"]
    assert isinstance(L, int) and L > 0, f"{name}: L must be positive int"
    assert isinstance(W, int) and W > 0, f"{name}: W must be positive int"
    pieces = data["pieces"]
    assert 1 <= len(pieces) <= 30, f"{name}: piece types {len(pieces)} out of [1, 30]"
    total_qty = sum(p["quantity"] for p in pieces)
    assert 1 <= total_qty <= 40, f"{name}: total quantity {total_qty} out of [1, 40]"

    seen_ids = set()
    set_area = 0.0
    max_verts = 0
    circle_types = 0
    poly_types = 0

    for p in pieces:
        pid = p["id"]
        assert pid not in seen_ids, f"{name}: duplicate id {pid}"
        seen_ids.add(pid)
        assert isinstance(p["quantity"], int) and p["quantity"] >= 1
        if "radius" in p:
            assert "vertices" not in p
            r = p["radius"]
            assert isinstance(r, int) and r >= 1, f"{name}/{pid}: radius must be int >= 1"
            set_area += p["quantity"] * math.pi * r * r
            circle_types += 1
        else:
            verts = p["vertices"]
            m = len(verts)
            assert 3 <= m <= 256, f"{name}/{pid}: vertex count {m} out of [3, 256]"
            max_verts = max(max_verts, m)
            sa = signed_area(verts)
            assert sa > 1e-6, f"{name}/{pid}: non-positive CCW area {sa}"
            # No consecutive duplicate vertices
            for i in range(m):
                a = verts[i]
                b = verts[(i + 1) % m]
                assert math.hypot(a[0] - b[0], a[1] - b[1]) > 1e-6, f"{name}/{pid}: duplicate consecutive vertex {i}"
            # Simple polygon check (non-adjacent edges do not intersect)
            for i in range(m):
                a, b = verts[i], verts[(i + 1) % m]
                for j in range(i + 2, m):
                    if i == 0 and j == m - 1:
                        continue
                    c, d = verts[j], verts[(j + 1) % m]
                    assert not _seg_intersect_strict_or_touch(a, b, c, d), (
                        f"{name}/{pid}: self-intersection between edge {i} and {j}"
                    )
            set_area += p["quantity"] * sa
            poly_types += 1

    return {
        "L": L,
        "W": W,
        "piece_types": len(pieces),
        "pieces_per_set": total_qty,
        "polygon_types": poly_types,
        "circle_types": circle_types,
        "max_vertices": max_verts,
        "set_area_mm2": round(set_area, 4),
        "upper_bound_n_max": int(math.floor((L * W) / set_area)) if set_area > 0 else 0,
    }


def build_all_cases() -> list[tuple[str, str, str, dict[str, Any]]]:
    """Return list of (filename, category, description, input_json)."""
    cases: list[tuple[str, str, str, dict[str, Any]]] = []

    # 1. Circles only (uniform)
    cases.append((
        "syn_01_circles_only_uniform.json",
        "circles",
        "Pure circle packing with uniform r=120 mm discs (tests exact circle-circle kerf, zero polygons).",
        {"L": 6000, "W": 1500, "pieces": [{"id": "C_120", "quantity": 6, "radius": 120}]},
    ))

    # 2. Circles only (mixed multi-radii)
    cases.append((
        "syn_02_circles_only_mixed.json",
        "circles",
        "Multi-radius Apollonian-style circle set (large + medium + small circles filling interstices).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "C_big", "quantity": 2, "radius": 240},
                {"id": "C_mid", "quantity": 4, "radius": 100},
                {"id": "C_small", "quantity": 6, "radius": 38},
                {"id": "C_tiny", "quantity": 8, "radius": 15},
            ],
        },
    ))

    # 3. Mixed circles + polygons
    cases.append((
        "syn_03_circle_polygon_mix.json",
        "mixed",
        "Mixed polygons (convex + concave) and exact circles requiring all 3 pair-distance kernels.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "R_main", "quantity": 2, "vertices": rect(420, 260)},
                {"id": "L_arm", "quantity": 2, "vertices": [[0, 0], [320, 0], [320, 90], [110, 90], [110, 300], [0, 300]]},
                {"id": "Tri_gusset", "quantity": 4, "vertices": [[0, 0], [180, 0], [60, 140]]},
                {"id": "C_button_lg", "quantity": 2, "radius": 85},
                {"id": "C_button_sm", "quantity": 4, "radius": 25},
            ],
        },
    ))

    # 4. Minimum radius r=1 circles
    cases.append((
        "syn_04_tiny_circles_r1.json",
        "circles",
        "Minimum integer circle radius r=1 mm alongside r=5 and r=200 mm circles (tests broad-phase & tolerance).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "C_r200", "quantity": 2, "radius": 200},
                {"id": "C_r5", "quantity": 6, "radius": 5},
                {"id": "C_r1", "quantity": 12, "radius": 1},
            ],
        },
    ))

    # 5. Deep L-shape interlocking
    cases.append((
        "syn_05_concave_L_interlock.json",
        "concave",
        "Deep L-shaped concave frame with a square block sized to nest neatly inside the notch with >= 1 mm gap.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "L_frame", "quantity": 2, "vertices": [[0, 0], [500, 0], [500, 120], [120, 120], [120, 500], [0, 500]]},
                {"id": "Notch_block", "quantity": 2, "vertices": rect(360, 360)},
            ],
        },
    ))

    # 6. Deep U/C pocket with circle + polygon fitting inside
    cases.append((
        "syn_06_concave_U_pocket.json",
        "concave",
        "Deep U-pocket concave polygon where an inner rectangle and circle can nest inside the cavity.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {
                    "id": "U_pocket",
                    "quantity": 2,
                    "vertices": [
                        [0, 0], [460, 0], [460, 420], [370, 420],
                        [370, 90], [90, 90], [90, 420], [0, 420],
                    ],
                },
                {"id": "Inner_rect", "quantity": 2, "vertices": rect(250, 140)},
                {"id": "Inner_disc", "quantity": 2, "radius": 80},
            ],
        },
    ))

    # 7. T-shape and H-shape interlocking concave pieces
    cases.append((
        "syn_07_concave_T_H_cross.json",
        "concave",
        "T-cross and H-beam concave shapes that achieve high density only through rotation and notch interlocking.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {
                    "id": "T_piece",
                    "quantity": 3,
                    "vertices": [
                        [110, 0], [210, 0], [210, 260], [320, 260],
                        [320, 360], [0, 360], [0, 260], [110, 260],
                    ],
                },
                {
                    "id": "H_piece",
                    "quantity": 2,
                    "vertices": [
                        [0, 0], [90, 0], [90, 150], [270, 150], [270, 0], [360, 0],
                        [360, 380], [270, 380], [270, 230], [90, 230], [90, 380], [0, 380],
                    ],
                },
            ],
        },
    ))

    # 8. Deep 8-point concave star + wedges fitting between spikes
    cases.append((
        "syn_08_concave_star_cavity.json",
        "concave",
        "Deep 8-point concave star (very low solidity) paired with small triangles fitting between spikes.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Star_8", "quantity": 2, "vertices": star_polygon(8, 280.0, 95.0)},
                {"id": "Wedge_sm", "quantity": 8, "vertices": [[0, 0], [110, 0], [55, 90]]},
            ],
        },
    ))

    # 9. Comb-shaped polygon with narrow slots
    comb_verts = [
        [0, 0], [520, 0], [520, 360], [460, 360], [460, 90],
        [380, 90], [380, 360], [320, 360], [320, 90],
        [240, 90], [240, 360], [180, 360], [180, 90],
        [100, 90], [100, 360], [0, 360],
    ]
    cases.append((
        "syn_09_concave_comb_teeth.json",
        "concave",
        "Multi-slot comb polygon with deep parallel cavities and matching bars that slide into slots.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Comb_base", "quantity": 2, "vertices": comb_verts},
                {"id": "Slot_bar", "quantity": 6, "vertices": rect(70, 240)},
            ],
        },
    ))

    # 10. Max 256-vertex smooth curved polygon
    cases.append((
        "syn_10_polygon_256_vertices_smooth.json",
        "high_vertex",
        "Exact upper-bound 256-vertex smooth curved polygons (tests checker and solver vertex-limit handling).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Curve_256_A", "quantity": 2, "vertices": wavy_polygon(256, 220.0, 45.0, 2, 18.0, 3)},
                {"id": "Curve_256_B", "quantity": 2, "vertices": regular_polygon(256, 150.0)},
            ],
        },
    ))

    # 11. Max 256-vertex deeply concave wavy polygon
    cases.append((
        "syn_11_polygon_256_vertices_concave.json",
        "high_vertex",
        "Exact 256-vertex highly concave 6-lobe polygon paired with 256-vertex crescent.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Lobe_256", "quantity": 2, "vertices": wavy_polygon(256, 230.0, 95.0, 6, 25.0, 3)},
                {"id": "Crescent_256", "quantity": 2, "vertices": c_crescent_polygon(240.0, 145.0, 70.0, arc_steps=127)},
            ],
        },
    ))

    # 12. Heavy collinear vertices
    cases.append((
        "syn_12_collinear_vertices_heavy.json",
        "collinear",
        "Polygons with numerous collinear points along straight edges (tests rigid-fit vertex retention and ray casting).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Rect_collinear_44", "quantity": 3, "vertices": subdivide_edges(rect(400, 250), 10)},
                {
                    "id": "L_collinear_48",
                    "quantity": 2,
                    "vertices": subdivide_edges([[0, 0], [360, 0], [360, 100], [100, 100], [100, 320], [0, 320]], 7),
                },
                {"id": "Tri_collinear_33", "quantity": 4, "vertices": subdivide_edges([[0, 0], [260, 0], [90, 210]], 10)},
            ],
        },
    ))

    # 13. Impossible n=0 (single piece larger than fabric)
    cases.append((
        "syn_13_impossible_too_large_n0.json",
        "impossible_n0",
        "Single piece (1600x1600) cannot fit on 6000x1500 fabric in any rotation; optimal valid solution is placements=[] (n=0).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Oversize_sq", "quantity": 1, "vertices": rect(1600, 1600)},
                {"id": "Small_rect", "quantity": 2, "vertices": rect(100, 100)},
            ],
        },
    ))

    # 14. Diagonal-only fit (requires non-axis-aligned rotation)
    cases.append((
        "syn_14_diag_only_rotation.json",
        "rotation_critical",
        "Bar 1250x120 on 1000x1000 square sheet: cannot fit at 0 or 90 deg, fits only when rotated near 45 deg.",
        {
            "L": 1000,
            "W": 1000,
            "pieces": [
                {"id": "Diag_bar", "quantity": 1, "vertices": rect(1250, 120)},
                {"id": "Corner_tri", "quantity": 2, "vertices": [[0, 0], [220, 0], [0, 220]]},
            ],
        },
    ))

    # 15. Impossible n=0 (each piece fits individually, but set area exceeds L*W)
    cases.append((
        "syn_15_impossible_set_area_exceeds_n0.json",
        "impossible_n0",
        "Every piece fits individually, but total set area (10,200,000 mm^2) exceeds fabric area (9,000,000 mm^2); optimal n=0.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Huge_panel", "quantity": 6, "vertices": rect(1700, 1000)},
            ],
        },
    ))

    # 16. Micro pieces yielding n > 100 (high density stress test)
    cases.append((
        "syn_16_micro_pieces_high_n.json",
        "high_density",
        "Tiny pattern set (~30,000 mm^2/set) yielding theoretical n_max = 300 (>1000 placed pieces) to stress broad-phase speed.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Tag_rect", "quantity": 3, "vertices": rect(80, 60)},
                {"id": "Tag_tri", "quantity": 2, "vertices": [[0, 0], [90, 0], [45, 70]]},
                {"id": "Tag_circ", "quantity": 2, "radius": 35},
            ],
        },
    ))

    # 17. Spec upper limits: 30 piece types, 40 total pieces per set
    pieces_30: list[dict[str, Any]] = []
    for k in range(25):
        qty = 2 if k < 10 else 1
        w = 90 + (k % 5) * 35
        h = 65 + (k // 5) * 28
        if k % 3 == 0:
            verts = [[0, 0], [r6(w), 0], [r6(w), r6(h * 0.45)], [r6(w * 0.45), r6(h * 0.45)], [r6(w * 0.45), r6(h)], [0, r6(h)]]
        elif k % 3 == 1:
            verts = [[0, 0], [r6(w), 0], [r6(w * 0.85), r6(h)], [r6(w * 0.15), r6(h * 0.9)]]
        else:
            verts = rect(w, h)
        pieces_30.append({"id": f"P_{k:02d}", "quantity": qty, "vertices": verts})
    for k in range(5):
        pieces_30.append({"id": f"C_{k:02d}", "quantity": 1, "radius": 25 + k * 12})
    cases.append((
        "syn_17_max_limits_30_types_40_pieces.json",
        "spec_limit",
        "Exact competition upper limit: 30 distinct piece types (25 polygons + 5 circles) summing to 40 pieces per set.",
        {"L": 6000, "W": 1500, "pieces": pieces_30},
    ))

    # 18. Asymmetric chiral left/right pairs (tests no-flip enforcement)
    sleeve_left = [[0, 0], [380, 0], [420, 140], [290, 260], [160, 240], [60, 190], [0, 90]]
    sleeve_right = mirror_x(sleeve_left)
    collar_left = [[0, 0], [300, 0], [300, 60], [140, 85], [40, 160], [0, 140]]
    collar_right = mirror_x(collar_left)
    cases.append((
        "syn_18_asymmetric_chiral_pairs.json",
        "chiral_no_flip",
        "Left and right mirrored garment pieces as distinct piece types (catches solvers that accidentally flip polygons).",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Sleeve_L", "quantity": 2, "vertices": sleeve_left},
                {"id": "Sleeve_R", "quantity": 2, "vertices": sleeve_right},
                {"id": "Collar_L", "quantity": 2, "vertices": collar_left},
                {"id": "Collar_R", "quantity": 2, "vertices": collar_right},
            ],
        },
    ))

    # 19. High-aspect-ratio needle slivers
    cases.append((
        "syn_19_thin_needle_slivers.json",
        "extreme_aspect",
        "Very long thin strips (2200x12 mm) and acute triangles stressing floating-point orientation and kerf checks.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Strap_long", "quantity": 4, "vertices": rect(2200, 12)},
                {"id": "Piping_sliver", "quantity": 6, "vertices": [[0, 0], [1400, 0], [1395, 10], [5, 10]]},
                {"id": "Needle_tri", "quantity": 4, "vertices": [[0, 0], [900, 0], [450, 18]]},
            ],
        },
    ))

    # 20. Non-standard fabric: narrow & long
    cases.append((
        "syn_20_fabric_narrow_long.json",
        "custom_fabric",
        "Non-standard narrow roll L=10000, W=600 mm (tests scripts/solvers that hardcode 6000x1500).",
        {
            "L": 10000,
            "W": 600,
            "pieces": [
                {"id": "Panel_A", "quantity": 2, "vertices": [[0, 0], [540, 0], [520, 260], [30, 280]]},
                {"id": "Panel_B", "quantity": 3, "vertices": rect(320, 180)},
                {"id": "Disc_C", "quantity": 2, "radius": 95},
            ],
        },
    ))

    # 21. Non-standard fabric: small square
    cases.append((
        "syn_21_fabric_square_small.json",
        "custom_fabric",
        "Non-standard small square sheet L=1000, W=1000 mm with compact mixed shapes.",
        {
            "L": 1000,
            "W": 1000,
            "pieces": [
                {"id": "Sq_L", "quantity": 2, "vertices": [[0, 0], [260, 0], [260, 80], [80, 80], [80, 260], [0, 260]]},
                {"id": "Sq_R", "quantity": 2, "vertices": rect(160, 120)},
                {"id": "Sq_C", "quantity": 2, "radius": 55},
            ],
        },
    ))

    # 22. Non-standard fabric: tall portrait (W > L)
    cases.append((
        "syn_22_fabric_portrait.json",
        "custom_fabric",
        "Non-standard portrait fabric L=1200, W=2400 mm (W > L, catches X/Y swap bugs in solver and SVG export).",
        {
            "L": 1200,
            "W": 2400,
            "pieces": [
                {"id": "Tall_panel", "quantity": 2, "vertices": [[0, 0], [420, 0], [380, 680], [40, 650]]},
                {"id": "Pocket", "quantity": 4, "vertices": rect(180, 210)},
                {"id": "Ring_disc", "quantity": 2, "radius": 90},
            ],
        },
    ))

    # 23. Tight kerf exact boundary fit
    cases.append((
        "syn_23_tight_kerf_exact_fit.json",
        "kerf_critical",
        "Exact grid 5x2 of 100x100 tiles on L=504, W=201 (g=1 mm makes n=5 exact; ignoring kerf or over-padding drops n).",
        {
            "L": 504,
            "W": 201,
            "pieces": [
                {"id": "Tile_100", "quantity": 2, "vertices": rect(100, 100)},
            ],
        },
    ))

    # 24. Concave C-crescent wrapping an exact circle
    cases.append((
        "syn_24_crescent_wrapping_circle.json",
        "concave_circle",
        "Deep concave C-crescent (inner r=130) paired with exact circle (r=126) that nests concentrically with 4 mm clearance.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Crescent_C", "quantity": 2, "vertices": c_crescent_polygon(210.0, 130.0, 65.0, arc_steps=32)},
                {"id": "Core_disc", "quantity": 2, "radius": 126},
            ],
        },
    ))

    # 25. Full kitchen-sink stress test
    cases.append((
        "syn_25_kitchen_sink_stress.json",
        "stress_all",
        "Combined stress case: 256-vertex concave polygon, collinear vertices, chiral pair, circles, and 40 total pieces/set.",
        {
            "L": 6000,
            "W": 1500,
            "pieces": [
                {"id": "Wavy_256", "quantity": 2, "vertices": wavy_polygon(256, 175.0, 55.0, 5, 15.0, 2)},
                {"id": "Crescent_128", "quantity": 2, "vertices": c_crescent_polygon(180.0, 105.0, 75.0, arc_steps=63)},
                {"id": "Collinear_box", "quantity": 4, "vertices": subdivide_edges(rect(190, 110), 6)},
                {"id": "Chiral_L", "quantity": 3, "vertices": sleeve_left},
                {"id": "Chiral_R", "quantity": 3, "vertices": sleeve_right},
                {"id": "Star_6", "quantity": 2, "vertices": star_polygon(6, 135.0, 55.0)},
                {"id": "C_90", "quantity": 2, "radius": 90},
                {"id": "C_40", "quantity": 6, "radius": 40},
                {"id": "C_12", "quantity": 8, "radius": 12},
                {"id": "Mini_tri", "quantity": 8, "vertices": [[0, 0], [75, 0], [30, 60]]},
            ],
        },
    ))

    return cases


def main() -> int:
    SYNTHETIC_DIR.mkdir(parents=True, exist_ok=True)
    cases = build_all_cases()
    assert len(cases) == 25, f"Expected 25 synthetic cases, got {len(cases)}"

    manifest_entries: list[dict[str, Any]] = []
    for fname, category, desc, data in cases:
        stats = validate_input_case(fname, data)
        out_path = SYNTHETIC_DIR / fname
        with open(out_path, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False, separators=(",", ":"))
            f.write("\n")
        manifest_entries.append({
            "file": fname,
            "category": category,
            "description": desc,
            **stats,
        })

    manifest = {
        "suite": "IT Hackathon 2026 Synthetic Edge-Case Suite",
        "count": len(manifest_entries),
        "cases": manifest_entries,
    }
    with open(SYNTHETIC_DIR / "manifest.json", "w", encoding="utf-8") as f:
        json.dump(manifest, f, ensure_ascii=False, indent=2)
        f.write("\n")

    print(f"Generated and validated {len(manifest_entries)} synthetic test cases in {SYNTHETIC_DIR}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
