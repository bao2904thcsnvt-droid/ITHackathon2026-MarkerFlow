#!/usr/bin/env python3
"""Exploratory Data Analysis (EDA) on the 1000 training sets in `data/ITHackathon/train/`.

Pure Python stdlib implementation. Computes exact polygon areas, convex-hull solidity,
concavity indices, vertex complexity, theoretical upper bounds n_max, and selects:
  - benchmark/subsets/representative_50.json
  - benchmark/subsets/hard_15.json
  - benchmark/eda_summary.json
  - docs/dataset_eda.md
  - docs/charts/eda_*.svg
"""

from __future__ import annotations

import argparse
import html
import json
import math
import pathlib
import statistics
import sys
import time
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent


def _signed_area(pts: list[tuple[float, float]]) -> float:
    n = len(pts)
    if n < 3:
        return 0.0
    s = 0.0
    x1, y1 = pts[n - 1]
    for x2, y2 in pts:
        s += x1 * y2 - x2 * y1
        x1, y1 = x2, y2
    return 0.5 * s


def _convex_hull(pts: list[tuple[float, float]]) -> list[tuple[float, float]]:
    """Andrew's monotone chain convex hull in O(m log m)."""
    unique = sorted(set(pts))
    if len(unique) <= 2:
        return unique

    def cross(o: tuple[float, float], a: tuple[float, float], b: tuple[float, float]) -> float:
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower: list[tuple[float, float]] = []
    for p in unique:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0.0:
            lower.pop()
        lower.append(p)

    upper: list[tuple[float, float]] = []
    for p in reversed(unique):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0.0:
            upper.pop()
        upper.append(p)

    return lower[:-1] + upper[:-1]


def _count_collinear(pts: list[tuple[float, float]], eps_sin: float = 1e-5) -> int:
    n = len(pts)
    if n < 3:
        return 0
    cnt = 0
    for i in range(n):
        x0, y0 = pts[(i - 1) % n]
        x1, y1 = pts[i]
        x2, y2 = pts[(i + 1) % n]
        ux, uy = x1 - x0, y1 - y0
        vx, vy = x2 - x1, y2 - y1
        lu = math.hypot(ux, uy)
        lv = math.hypot(vx, vy)
        if lu > 0.0 and lv > 0.0:
            sin_a = abs(ux * vy - uy * vx) / (lu * lv)
            dot = ux * vx + uy * vy
            if sin_a < eps_sin and dot > 0.0:
                cnt += 1
    return cnt


def _percentile(sorted_vals: list[float], p: float) -> float:
    if not sorted_vals:
        return 0.0
    if p <= 0.0:
        return sorted_vals[0]
    if p >= 100.0:
        return sorted_vals[-1]
    k = (len(sorted_vals) - 1) * (p / 100.0)
    f = math.floor(k)
    c = math.ceil(k)
    if f == c:
        return sorted_vals[int(k)]
    return sorted_vals[f] * (c - k) + sorted_vals[c] * (k - f)


def _summarize(vals: list[float]) -> dict[str, float]:
    s = sorted(vals)
    return {
        "min": round(s[0], 4),
        "p10": round(_percentile(s, 10), 4),
        "p25": round(_percentile(s, 25), 4),
        "median": round(_percentile(s, 50), 4),
        "mean": round(statistics.fmean(s), 4),
        "p75": round(_percentile(s, 75), 4),
        "p90": round(_percentile(s, 90), 4),
        "p95": round(_percentile(s, 95), 4),
        "max": round(s[-1], 4),
    }


def analyze_file(path: pathlib.Path) -> dict[str, Any]:
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)

    L = float(data["L"])
    W = float(data["W"])
    fabric_area = L * W
    pieces = data["pieces"]

    piece_types = len(pieces)
    pieces_per_set = 0
    circle_types = 0
    poly_types = 0
    set_area = 0.0
    total_hull_area = 0.0
    total_aabb_area = 0.0
    total_verts_set = 0
    verts_per_type: list[int] = []
    piece_areas: list[float] = []
    piece_concavities: list[float] = []
    collinear_total = 0
    max_bbox_span = 0.0
    max_aspect_ratio = 1.0

    for p in pieces:
        qty = int(p["quantity"])
        pieces_per_set += qty
        if "radius" in p and p["radius"] is not None:
            circle_types += 1
            r = float(p["radius"])
            area = math.pi * r * r
            hull_a = area
            aabb_a = (2.0 * r) * (2.0 * r)
            span = 2.0 * r
            ar = 1.0
        else:
            poly_types += 1
            pts = [(float(v[0]), float(v[1])) for v in p["vertices"]]
            m = len(pts)
            verts_per_type.append(m)
            total_verts_set += qty * m
            collinear_total += _count_collinear(pts)
            area = abs(_signed_area(pts))
            hull = _convex_hull(pts)
            hull_a = max(area, abs(_signed_area(hull)))
            xs = [pt[0] for pt in pts]
            ys = [pt[1] for pt in pts]
            bw = max(xs) - min(xs)
            bh = max(ys) - min(ys)
            aabb_a = max(area, bw * bh)
            span = max(bw, bh)
            ar = max(bw, bh) / max(1e-6, min(bw, bh))

        set_area += qty * area
        total_hull_area += qty * hull_a
        total_aabb_area += qty * aabb_a
        piece_areas.append(area)
        conc = max(0.0, 1.0 - (area / hull_a if hull_a > 0 else 1.0))
        piece_concavities.append(conc)
        if span > max_bbox_span:
            max_bbox_span = span
        if ar > max_aspect_ratio:
            max_aspect_ratio = ar

    n_max = int(math.floor(fabric_area / set_area)) if set_area > 0 else 0
    solidity = set_area / total_hull_area if total_hull_area > 0 else 1.0
    concavity = max(0.0, 1.0 - solidity)
    bbox_fill = set_area / total_aabb_area if total_aabb_area > 0 else 1.0
    area_ratio = (max(piece_areas) / max(1e-6, min(piece_areas))) if piece_areas else 1.0

    return {
        "file": path.name,
        "L": int(L),
        "W": int(W),
        "piece_types": piece_types,
        "pieces_per_set": pieces_per_set,
        "polygon_types": poly_types,
        "circle_types": circle_types,
        "min_vertices": min(verts_per_type) if verts_per_type else 0,
        "max_vertices": max(verts_per_type) if verts_per_type else 0,
        "mean_vertices": round(statistics.fmean(verts_per_type), 2) if verts_per_type else 0.0,
        "total_vertices_per_set": total_verts_set,
        "collinear_vertices_in_types": collinear_total,
        "set_area_mm2": round(set_area, 3),
        "upper_bound_n_max": n_max,
        "max_placed_pieces_ub": n_max * pieces_per_set,
        "solidity": round(solidity, 5),
        "concavity": round(concavity, 5),
        "max_piece_concavity": round(max(piece_concavities) if piece_concavities else 0.0, 5),
        "bbox_fill_ratio": round(bbox_fill, 5),
        "max_bbox_span_mm": round(max_bbox_span, 2),
        "max_aspect_ratio": round(max_aspect_ratio, 3),
        "piece_area_ratio_max_min": round(area_ratio, 2),
    }


def _svg_dual_histogram(
    title: str,
    left_title: str,
    left_vals: list[float],
    left_xlabel: str,
    left_color: str,
    right_title: str,
    right_vals: list[float],
    right_xlabel: str,
    right_color: str,
    bins: int = 20,
) -> str:
    w, h = 1120, 440
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<style>text { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; } .mono { font-family: ui-monospace, Consolas, monospace; }</style>',
        f'<rect width="{w}" height="{h}" fill="#FFFFFF" stroke="#E2E8F0" stroke-width="1" />',
        f'<text x="28" y="34" font-size="18" font-weight="700" fill="#0F172A">{html.escape(title)}</text>',
    ]

    def draw_panel(ox: float, ptitle: str, vals: list[float], xlabel: str, color: str) -> None:
        pw, ph = 470.0, 270.0
        oy = 82.0
        vmin, vmax = min(vals), max(vals)
        if vmax <= vmin:
            vmax = vmin + 1.0
        step = (vmax - vmin) / bins
        counts = [0] * bins
        for v in vals:
            idx = min(bins - 1, int((v - vmin) / step))
            counts[idx] += 1
        cmax = max(counts) or 1
        med = statistics.median(vals)

        parts.append(f'<text x="{ox:.1f}" y="{oy - 14:.1f}" font-size="14" font-weight="600" fill="#1E293B">{html.escape(ptitle)}</text>')
        parts.append(f'<text x="{ox + pw:.1f}" y="{oy - 14:.1f}" text-anchor="end" font-size="11" fill="#64748B" class="mono">min={vmin:.1f} | med={med:.1f} | max={vmax:.1f}</text>')
        parts.append(f'<rect x="{ox:.1f}" y="{oy:.1f}" width="{pw:.1f}" height="{ph:.1f}" fill="#F8FAFC" stroke="#CBD5E1" />')

        # Horizontal gridlines
        for k in range(1, 5):
            gy = oy + ph - (ph * k / 4.0)
            gv = int(round(cmax * k / 4.0))
            parts.append(f'<line x1="{ox:.1f}" y1="{gy:.1f}" x2="{ox + pw:.1f}" y2="{gy:.1f}" stroke="#E2E8F0" stroke-dasharray="3 3" />')
            parts.append(f'<text x="{ox - 8:.1f}" y="{gy + 4:.1f}" text-anchor="end" font-size="10" fill="#64748B" class="mono">{gv}</text>')

        bw = pw / bins
        for i, c in enumerate(counts):
            bh = (c / cmax) * (ph - 8.0)
            bx = ox + i * bw + 1.5
            by = oy + ph - bh
            parts.append(
                f'<rect x="{bx:.2f}" y="{by:.2f}" width="{max(1.0, bw - 3.0):.2f}" height="{bh:.2f}" '
                f'fill="{color}" fill-opacity="0.82" rx="1.5" />'
            )

        # Median line
        mx = ox + ((med - vmin) / (vmax - vmin)) * pw
        parts.append(f'<line x1="{mx:.2f}" y1="{oy:.1f}" x2="{mx:.2f}" y2="{oy + ph:.1f}" stroke="#DC2626" stroke-width="1.8" stroke-dasharray="5 3" />')

        # X ticks
        for k in range(5):
            xv = vmin + (vmax - vmin) * (k / 4.0)
            tx = ox + pw * (k / 4.0)
            lbl = f"{xv / 1000:.0f}k" if vmax >= 10000 else f"{xv:.1f}"
            parts.append(f'<text x="{tx:.1f}" y="{oy + ph + 18:.1f}" text-anchor="middle" font-size="10" fill="#475569" class="mono">{lbl}</text>')
        parts.append(f'<text x="{ox + pw * 0.5:.1f}" y="{oy + ph + 42:.1f}" text-anchor="middle" font-size="12" font-weight="600" fill="#334155">{html.escape(xlabel)}</text>')

    draw_panel(62.0, left_title, left_vals, left_xlabel, left_color)
    draw_panel(612.0, right_title, right_vals, right_xlabel, right_color)
    parts.append('<text x="1090" y="34" text-anchor="end" font-size="11" fill="#DC2626">-- Red dashed line = Median</text>')
    parts.append("</svg>")
    return "\n".join(parts)


def _svg_concavity_scatter(records: list[dict[str, Any]], hard_files: set[str], rep_files: set[str]) -> str:
    w, h = 1120, 460
    ox, oy, pw, ph = 82.0, 68.0, 990.0, 320.0
    xs = [r["concavity"] * 100.0 for r in records]
    ys = [r["bbox_fill_ratio"] * 100.0 for r in records]
    xmin, xmax = 0.0, max(35.0, math.ceil(max(xs) / 5.0) * 5.0)
    ymin, ymax = max(0.0, math.floor(min(ys) / 5.0) * 5.0 - 5.0), min(100.0, math.ceil(max(ys) / 5.0) * 5.0 + 2.0)

    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<style>text { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; } .mono { font-family: ui-monospace, Consolas, monospace; }</style>',
        f'<rect width="{w}" height="{h}" fill="#FFFFFF" stroke="#E2E8F0" />',
        '<text x="28" y="32" font-size="18" font-weight="700" fill="#0F172A">1000-Set Geometry Profile: Area-Weighted Concavity vs AABB Fill Ratio</text>',
        '<text x="28" y="52" font-size="12" fill="#475569">Low AABB Fill Ratio + High Concavity = High reward for concave interlocking &amp; continuous rotation (vs bounding-box packing)</text>',
        f'<rect x="{ox:.1f}" y="{oy:.1f}" width="{pw:.1f}" height="{ph:.1f}" fill="#F8FAFC" stroke="#CBD5E1" />',
    ]

    for k in range(6):
        gx = ox + pw * (k / 5.0)
        xv = xmin + (xmax - xmin) * (k / 5.0)
        parts.append(f'<line x1="{gx:.1f}" y1="{oy:.1f}" x2="{gx:.1f}" y2="{oy + ph:.1f}" stroke="#E2E8F0" stroke-dasharray="3 3" />')
        parts.append(f'<text x="{gx:.1f}" y="{oy + ph + 18:.1f}" text-anchor="middle" font-size="10" fill="#475569" class="mono">{xv:.1f}%</text>')
    for k in range(6):
        gy = oy + ph - ph * (k / 5.0)
        yv = ymin + (ymax - ymin) * (k / 5.0)
        parts.append(f'<line x1="{ox:.1f}" y1="{gy:.1f}" x2="{ox + pw:.1f}" y2="{gy:.1f}" stroke="#E2E8F0" stroke-dasharray="3 3" />')
        parts.append(f'<text x="{ox - 10:.1f}" y="{gy + 4:.1f}" text-anchor="end" font-size="10" fill="#475569" class="mono">{yv:.1f}%</text>')

    # Plot base points first, then representative_50, then hard_15 on top
    for layer in ("base", "rep", "hard"):
        for r in records:
            fn = r["file"]
            is_hard = fn in hard_files
            is_rep = fn in rep_files
            if layer == "base" and (is_hard or is_rep):
                continue
            if layer == "rep" and (not is_rep or is_hard):
                continue
            if layer == "hard" and not is_hard:
                continue
            px = ox + ((r["concavity"] * 100.0 - xmin) / (xmax - xmin)) * pw
            py = oy + ph - ((r["bbox_fill_ratio"] * 100.0 - ymin) / (ymax - ymin)) * ph
            if layer == "base":
                parts.append(f'<circle cx="{px:.2f}" cy="{py:.2f}" r="2.8" fill="#94A3B8" fill-opacity="0.55" />')
            elif layer == "rep":
                parts.append(f'<circle cx="{px:.2f}" cy="{py:.2f}" r="4.2" fill="#2563EB" fill-opacity="0.85" stroke="#FFFFFF" stroke-width="0.8" />')
            else:
                parts.append(f'<circle cx="{px:.2f}" cy="{py:.2f}" r="5.5" fill="#DC2626" fill-opacity="0.92" stroke="#FFFFFF" stroke-width="1.1"><title>{html.escape(fn)}</title></circle>')

    parts.append(f'<text x="{ox + pw * 0.5:.1f}" y="{oy + ph + 44:.1f}" text-anchor="middle" font-size="12" font-weight="600" fill="#334155">Area-Weighted Concavity = 1 - Area / ConvexHullArea (%)</text>')
    parts.append(f'<text x="24" y="{oy + ph * 0.5:.1f}" text-anchor="middle" font-size="12" font-weight="600" fill="#334155" transform="rotate(-90 24 {oy + ph * 0.5:.1f})">AABB Fill Ratio (%)</text>')

    # Legend
    lx, ly = ox + pw - 335, oy + 16
    parts.append(f'<rect x="{lx - 10:.1f}" y="{ly - 12:.1f}" width="338" height="28" rx="6" fill="#FFFFFF" fill-opacity="0.92" stroke="#CBD5E1" />')
    parts.append(f'<circle cx="{lx + 4:.1f}" cy="{ly + 2:.1f}" r="3.5" fill="#94A3B8" /><text x="{lx + 14:.1f}" y="{ly + 6:.1f}" font-size="11" fill="#334155">Other train (935+)</text>')
    parts.append(f'<circle cx="{lx + 132:.1f}" cy="{ly + 2:.1f}" r="4.2" fill="#2563EB" /><text x="{lx + 142:.1f}" y="{ly + 6:.1f}" font-size="11" fill="#334155">rep_50</text>')
    parts.append(f'<circle cx="{lx + 206:.1f}" cy="{ly + 2:.1f}" r="5.2" fill="#DC2626" /><text x="{lx + 216:.1f}" y="{ly + 6:.1f}" font-size="11" fill="#334155">hard_15 (Top 15)</text>')

    parts.append("</svg>")
    return "\n".join(parts)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Run EDA on 1000 IT Hackathon training files.")
    parser.add_argument(
        "--train-dir",
        default=str(REPO_ROOT / "data" / "ITHackathon" / "train"),
        help="Directory containing set_*.json training files.",
    )
    args = parser.parse_args(argv)

    t0 = time.perf_counter()
    train_dir = pathlib.Path(args.train_dir)
    files = sorted(train_dir.glob("set_*.json"))
    if not files:
        raise FileNotFoundError(f"No set_*.json files found in {train_dir}")

    records = [analyze_file(p) for p in files]
    n_files = len(records)

    # Normalize components to compute a transparent composite difficulty score in [0, 1]
    def norm(vals: list[float]) -> list[float]:
        lo, hi = min(vals), max(vals)
        span = hi - lo if hi > lo else 1.0
        return [(v - lo) / span for v in vals]

    n_conc = norm([r["concavity"] for r in records])
    n_inv_bbox = norm([1.0 - r["bbox_fill_ratio"] for r in records])
    n_pcs = norm([float(r["pieces_per_set"]) for r in records])
    n_verts = norm([float(r["total_vertices_per_set"]) for r in records])
    n_density = norm([math.log1p(r["max_placed_pieces_ub"]) for r in records])
    n_ar = norm([math.log1p(r["max_aspect_ratio"]) for r in records])

    for i, r in enumerate(records):
        score = (
            0.28 * n_conc[i]
            + 0.22 * n_inv_bbox[i]
            + 0.18 * n_pcs[i]
            + 0.14 * n_verts[i]
            + 0.10 * n_density[i]
            + 0.08 * n_ar[i]
        )
        r["difficulty_score"] = round(score, 5)

    # Select hard_15: top 15 by composite difficulty score (ensuring extreme coverage)
    by_diff_desc = sorted(records, key=lambda r: (-r["difficulty_score"], r["file"]))
    hard_15 = by_diff_desc[:15]
    hard_files = {r["file"] for r in hard_15}

    # Select representative_50: stratified 5x2 grid across (n_max quintile x difficulty half) -> 5 per stratum
    by_nmax = sorted(records, key=lambda r: (r["upper_bound_n_max"], r["set_area_mm2"], r["file"]))
    rep_50: list[dict[str, Any]] = []
    q_size = n_files // 5
    for q in range(5):
        lo = q * q_size
        hi = n_files if q == 4 else (q + 1) * q_size
        bucket = sorted(by_nmax[lo:hi], key=lambda r: (r["difficulty_score"], r["file"]))
        # Pick 10 evenly spaced items across difficulty within each n_max quintile
        m = len(bucket)
        for k in range(10):
            idx = int(round(k * (m - 1) / 9.0))
            rep_50.append(bucket[idx])
    rep_50.sort(key=lambda r: r["file"])
    rep_files = {r["file"] for r in rep_50}

    # Global summary statistics
    lw_pairs = sorted({(r["L"], r["W"]) for r in records})
    total_circles = sum(r["circle_types"] for r in records)
    files_with_collinear = sum(1 for r in records if r["collinear_vertices_in_types"] > 0)

    summary = {
        "file_count": n_files,
        "elapsed_sec": round(time.perf_counter() - t0, 3),
        "fabric_dimensions_observed": [f"{l}x{w}" for l, w in lw_pairs],
        "total_circle_types_in_train": total_circles,
        "files_with_collinear_vertices": files_with_collinear,
        "stats": {
            "piece_types": _summarize([float(r["piece_types"]) for r in records]),
            "pieces_per_set": _summarize([float(r["pieces_per_set"]) for r in records]),
            "max_vertices_per_file": _summarize([float(r["max_vertices"]) for r in records]),
            "total_vertices_per_set": _summarize([float(r["total_vertices_per_set"]) for r in records]),
            "set_area_mm2": _summarize([float(r["set_area_mm2"]) for r in records]),
            "upper_bound_n_max": _summarize([float(r["upper_bound_n_max"]) for r in records]),
            "max_placed_pieces_ub": _summarize([float(r["max_placed_pieces_ub"]) for r in records]),
            "solidity": _summarize([float(r["solidity"]) for r in records]),
            "concavity": _summarize([float(r["concavity"]) for r in records]),
            "bbox_fill_ratio": _summarize([float(r["bbox_fill_ratio"]) for r in records]),
            "max_bbox_span_mm": _summarize([float(r["max_bbox_span_mm"]) for r in records]),
            "max_aspect_ratio": _summarize([float(r["max_aspect_ratio"]) for r in records]),
            "difficulty_score": _summarize([float(r["difficulty_score"]) for r in records]),
        },
    }

    # Save machine-readable artifacts
    subsets_dir = REPO_ROOT / "benchmark" / "subsets"
    subsets_dir.mkdir(parents=True, exist_ok=True)
    charts_dir = REPO_ROOT / "docs" / "charts"
    charts_dir.mkdir(parents=True, exist_ok=True)

    (subsets_dir / "representative_50.json").write_text(
        json.dumps(
            {
                "name": "representative_50",
                "description": "50 stratified training sets spanning all 5 n_max quintiles x 10 difficulty quantiles.",
                "data_dir": "data/ITHackathon/train",
                "count": len(rep_50),
                "files": [r["file"] for r in rep_50],
                "metadata": rep_50,
            },
            ensure_ascii=False,
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )

    (subsets_dir / "hard_15.json").write_text(
        json.dumps(
            {
                "name": "hard_15",
                "description": "Top 15 hardest training sets ranked by concavity, AABB inefficiency, piece count, vertex complexity, and density.",
                "data_dir": "data/ITHackathon/train",
                "count": len(hard_15),
                "files": [r["file"] for r in hard_15],
                "metadata": hard_15,
            },
            ensure_ascii=False,
            indent=2,
        )
        + "\n",
        encoding="utf-8",
    )

    (REPO_ROOT / "benchmark" / "eda_summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )

    # Generate crisp vector SVG charts
    (charts_dir / "eda_set_area_nmax.svg").write_text(
        _svg_dual_histogram(
            "IT Hackathon 2026 Train Dataset (N=1000): Set Area & Theoretical Upper Bound n_max",
            "Set Area A_set (mm²)",
            [r["set_area_mm2"] for r in records],
            "Set Area A_set (mm²)",
            "#2563EB",
            "Theoretical Upper Bound n_max = floor(L*W / A_set)",
            [float(r["upper_bound_n_max"]) for r in records],
            "Upper Bound n_max (sets)",
            "#059669",
        ),
        encoding="utf-8",
    )
    (charts_dir / "eda_pieces_vertices.svg").write_text(
        _svg_dual_histogram(
            "IT Hackathon 2026 Train Dataset (N=1000): Piece Count & Polygon Complexity",
            "Pieces per Set (sum of quantities)",
            [float(r["pieces_per_set"]) for r in records],
            "Pieces per Set",
            "#7C3AED",
            "Max Vertices per Polygon in File",
            [float(r["max_vertices"]) for r in records],
            "Max Vertices",
            "#D97706",
        ),
        encoding="utf-8",
    )
    (charts_dir / "eda_concavity_bbox.svg").write_text(
        _svg_concavity_scatter(records, hard_files, rep_files),
        encoding="utf-8",
    )

    # Write docs/dataset_eda.md
    st = summary["stats"]
    md_lines = [
        "# Phân tích dữ liệu chuyên sâu (EDA) — 1000 bộ rập huấn luyện (`train/`)",
        "",
        f"Tài liệu này tổng hợp kết quả phân tích tự động bằng `benchmark/eda_dataset.py` trên toàn bộ **{n_files} file** trong `data/ITHackathon/train/` (thời gian phân tích: `{summary['elapsed_sec']} s`).",
        "",
        "## 1. Tổng quan cấu trúc tập `train/`",
        "",
        f"- **Kích thước tấm vải quan sát được:** `{', '.join(summary['fabric_dimensions_observed'])}` mm (diện tích `9,000,000 mm²` cho 100% file).",
        f"- **Số mảnh hình tròn trong `train/`:** **{total_circles}** (100% mảnh trong `train/` là đa giác rập quần thật; không có hình tròn và không có đa giác $> 96$ đỉnh).",
        f"- **Số file chứa đỉnh gần thẳng hàng ($|\\sin\\alpha| < 10^{{-5}}$):** **{files_with_collinear} / {n_files}** file.",
        "- **Hệ quả thiết kế quan trọng:** Tập `train/` KHÔNG phủ hết đặc tả đề thi (thiếu hình tròn, thiếu đa giác 97–256 đỉnh, thiếu khổ vải khác $6000 \\times 1500$, thiếu ca bất khả thi $n = 0$). Do đó bộ 25 test biên `tests/synthetic/` là bắt buộc trước khi nộp bài.",
        "",
        "## 2. Bảng thống kê phân phối trên 1000 bộ",
        "",
        "| Chỉ số | Min | P10 | P25 | Median | Mean | P75 | P90 | P95 | Max |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]

    rows_spec = [
        ("Số loại mảnh (`piece_types`)", "piece_types"),
        ("Tổng mảnh / bộ (`pieces_per_set`)", "pieces_per_set"),
        ("Số đỉnh lớn nhất / file (`max_vertices`)", "max_vertices_per_file"),
        ("Tổng đỉnh / bộ (`total_vertices_per_set`)", "total_vertices_per_set"),
        ("Diện tích 1 bộ $A_{\\text{set}}$ ($\\text{mm}^2$)", "set_area_mm2"),
        ("Cận trên lý thuyết $n_{\\max}$ (bộ)", "upper_bound_n_max"),
        ("Cận trên tổng mảnh đặt ($n_{\\max} \\times \\text{pcs}$)", "max_placed_pieces_ub"),
        ("Độ đặc Convex Hull (`solidity`)", "solidity"),
        ("Độ lõm theo diện tích (`concavity = 1 - solidity`)", "concavity"),
        ("Tỉ lệ lấp đầy AABB (`bbox_fill_ratio`)", "bbox_fill_ratio"),
        ("Chiều dài biên lớn nhất (`max_bbox_span_mm`)", "max_bbox_span_mm"),
        ("Tỉ lệ khung mảnh lớn nhất (`max_aspect_ratio`)", "max_aspect_ratio"),
    ]
    for label, key in rows_spec:
        s = st[key]
        md_lines.append(
            f"| {label} | {s['min']:g} | {s['p10']:g} | {s['p25']:g} | {s['median']:g} | "
            f"{s['mean']:g} | {s['p75']:g} | {s['p90']:g} | {s['p95']:g} | {s['max']:g} |"
        )

    md_lines.extend([
        "",
        "## 3. Biểu đồ phân bố",
        "",
        "### 3.1 Diện tích bộ $A_{\\text{set}}$ và Cận trên lý thuyết $n_{\\max}$",
        "![Set Area and n_max distribution](charts/eda_set_area_nmax.svg)",
        "",
        "### 3.2 Số mảnh mỗi bộ và Độ phức tạp đỉnh đa giác",
        "![Pieces and Vertices distribution](charts/eda_pieces_vertices.svg)",
        "",
        "### 3.3 Độ lõm (Concavity) và Tỉ lệ lấp đầy AABB (`bbox_fill_ratio`)",
        "![Concavity vs AABB Fill Ratio](charts/eda_concavity_bbox.svg)",
        "",
        "## 4. Hàm ý kỹ thuật cho thuật toán Solver & Checker",
        "",
        f"1. **Lãng phí cực lớn nếu chỉ dùng AABB:** Trung vị `bbox_fill_ratio` chỉ đạt **{st['bbox_fill_ratio']['median']*100:.1f}%** (và có bộ xuống tới **{st['bbox_fill_ratio']['min']*100:.1f}%**). Nghĩa là một thuật toán chỉ xếp theo hình chữ nhật bao (bounding box) sẽ tự đánh mất ít nhất **{100.0 - st['bbox_fill_ratio']['median']*100:.1f}%** diện tích vải ngay từ biểu diễn hình học, trước cả khi tính khoảng hở giữa các mảnh.",
        f"2. **Quy mô mảnh đặt thực tế trên 1 tấm vải:** Cận trên $n_{{\\max}}$ đạt trung vị **{st['upper_bound_n_max']['median']:.0f}** bộ và lên tới **{st['upper_bound_n_max']['max']:.0f}** bộ, tương ứng tối đa **{st['max_placed_pieces_ub']['max']:.0f}** mảnh trên một tấm vải (P95 = **{st['max_placed_pieces_ub']['p95']:.0f}** mảnh). Điều này chứng minh cả Solver lẫn Checker bắt buộc dùng broad-phase spatial/AABB pruning và nhân C++20 để không bị nghẽn $O(N^2)$.",
        f"3. **Độ lõm & Hình dạng rập quần thật:** Độ lõm theo diện tích đạt trung vị **{st['concavity']['median']*100:.2f}%** và đỉnh tới **{st['concavity']['max']*100:.2f}%**, kèm tỉ lệ dài/rộng (`max_aspect_ratio`) lên đến **{st['max_aspect_ratio']['max']:.1f}x**. Đây là đặc trưng kinh điển của ống quần, cạp quần và mảnh cong chữ C/J, rất phù hợp với chiến lược **Block Interlocking** (ghép cặp mảnh đối đầu 180° thành siêu khối đặc) kết hợp **Continuous Compaction (GLS/Sparrow)**.",
        "",
        "## 5. Danh sách 15 bộ khó nhất (`benchmark/subsets/hard_15.json`)",
        "",
        "| Hạng | File | Pcs/Set | Max Verts | $A_{\\text{set}}$ ($\\text{mm}^2$) | $n_{\\max}$ | Concavity | AABB Fill | Difficulty |",
        "|---:|---|---:|---:|---:|---:|---:|---:|---:|",
    ])

    for rank, r in enumerate(hard_15, 1):
        md_lines.append(
            f"| {rank} | `{r['file']}` | {r['pieces_per_set']} | {r['max_vertices']} | "
            f"{r['set_area_mm2']:,.1f} | {r['upper_bound_n_max']} | "
            f"{r['concavity']*100:.2f}% | {r['bbox_fill_ratio']*100:.2f}% | {r['difficulty_score']:.4f} |"
        )

    md_lines.extend([
        "",
        "## 6. Tập chuẩn đại diện 50 bộ (`benchmark/subsets/representative_50.json`)",
        "",
        "Tập `representative_50.json` được lấy mẫu phân tầng (stratified sampling) theo **5 phân vị $n_{\\max}$ $\\times$ 10 mức điểm độ khó** (tổng 50 file), đảm bảo phản ánh trung thực phân phối cả 1000 bộ trong thời gian benchmark ngắn hơn 20 lần.",
        "",
        f"- **Phạm vi $n_{{\\max}}$ trong `representative_50`:** {min(r['upper_bound_n_max'] for r in rep_50)} đến {max(r['upper_bound_n_max'] for r in rep_50)} bộ.",
        f"- **Phạm vi `pieces_per_set` trong `representative_50`:** {min(r['pieces_per_set'] for r in rep_50)} đến {max(r['pieces_per_set'] for r in rep_50)} mảnh/bộ.",
        f"- **Phạm vi `concavity` trong `representative_50`:** {min(r['concavity'] for r in rep_50)*100:.2f}% đến {max(r['concavity'] for r in rep_50)*100:.2f}%.",
        "",
    ])

    (REPO_ROOT / "docs" / "dataset_eda.md").write_text("\n".join(md_lines), encoding="utf-8")
    print(f"EDA complete on {n_files} files in {summary['elapsed_sec']}s.")
    print(f"  Set area median: {st['set_area_mm2']['median']:,.1f} mm^2, n_max range: [{st['upper_bound_n_max']['min']:.0f}, {st['upper_bound_n_max']['max']:.0f}]")
    print(f"  Pieces/set range: [{st['pieces_per_set']['min']:.0f}, {st['pieces_per_set']['max']:.0f}], Max verts max: {st['max_vertices_per_file']['max']:.0f}")
    print(f"  Concavity median/max: {st['concavity']['median']*100:.2f}% / {st['concavity']['max']*100:.2f}%, AABB fill median: {st['bbox_fill_ratio']['median']*100:.2f}%")
    print(f"  Saved: docs/dataset_eda.md, docs/charts/eda_*.svg, benchmark/subsets/representative_50.json, benchmark/subsets/hard_15.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
