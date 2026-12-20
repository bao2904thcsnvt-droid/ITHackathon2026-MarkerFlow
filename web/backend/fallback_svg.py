"""
High-precision Industrial CAD SVG Exporter (Fallback when checker.svg_export is absent).
Correctly transforms problem coordinates (Y-up, origin bottom-left) to SVG (Y-down).
Renders true SVG <circle> elements for circular pieces and <polygon> elements for polygons.
"""

from __future__ import annotations

import html
from typing import Any, Dict, List, Optional

from .geometry import is_circle_piece


SET_PALETTE = [
    "#2563eb", "#0891b2", "#059669", "#d97706", "#7c3aed",
    "#db2777", "#dc2626", "#4f46e5", "#0d9488", "#65a30d",
    "#ea580c", "#9333ea", "#0284c7", "#16a34a", "#ca8a04",
    "#e11d48", "#6366f1", "#14b8a6", "#f59e0b", "#8b5cf6",
]


def _set_color(set_id: int) -> str:
    return SET_PALETTE[(max(1, set_id) - 1) % len(SET_PALETTE)]


def export_svg(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
    check_result: Optional[Dict[str, Any]] = None,
) -> str:
    L = float(input_data["L"])
    W = float(input_data["W"])
    piece_map = {str(p["id"]): p for p in input_data.get("pieces", [])}

    margin_left = 180.0
    margin_right = 80.0
    margin_top = 150.0
    margin_bottom = 140.0
    total_w = L + margin_left + margin_right
    total_h = W + margin_top + margin_bottom

    def sx(x: float) -> float:
        return margin_left + x

    def sy(y: float) -> float:
        # Critical geometry rule: Y-up (0 at bottom, W at top) -> SVG Y-down
        return margin_top + (W - y)

    lines: List[str] = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        (
            f'<svg xmlns="http://www.w3.org/2000/svg" '
            f'viewBox="0 0 {total_w:.2f} {total_h:.2f}" '
            f'width="{total_w / 3.0:.1f}" height="{total_h / 3.0:.1f}" '
            f'preserveAspectRatio="xMidYMid meet">'
        ),
        "<defs>",
        "  <style>",
        "    .title { font-family: 'Segoe UI', system-ui, sans-serif; font-weight: 700; fill: #0f172a; }",
        "    .meta { font-family: Consolas, 'Courier New', monospace; fill: #334155; }",
        "    .tick { font-family: Consolas, 'Courier New', monospace; font-size: 28px; fill: #475569; }",
        "    .axis-label { font-family: 'Segoe UI', system-ui, sans-serif; font-size: 32px; font-weight: 600; fill: #1e293b; }",
        "  </style>",
        "</defs>",
        # Background canvas
        f'<rect x="0" y="0" width="{total_w:.2f}" height="{total_h:.2f}" fill="#f8fafc"/>',
        # Header title block
        f'<text x="{margin_left:.1f}" y="58" class="title" font-size="48">MarkerFlow Studio — CAD Cutting Marker ({L:.0f} × {W:.0f} mm)</text>',
    ]

    if check_result:
        status = "VALID" if check_result.get("valid") else "INVALID"
        status_color = "#059669" if check_result.get("valid") else "#dc2626"
        n_val = check_result.get("n", 0)
        util_pct = float(check_result.get("utilization", 0.0)) * 100.0
        waste = float(check_result.get("waste_area", 0.0))
        min_cl = check_result.get("min_clearance_mm")
        cl_txt = f"{min_cl:.4f} mm" if min_cl is not None else "N/A"
        lines.append(
            f'<text x="{margin_left:.1f}" y="112" class="meta" font-size="32">'
            f'<tspan fill="{status_color}" font-weight="700">[{status}]</tspan>'
            f'  Sets n={n_val}  |  Utilization={util_pct:.2f}%  |  '
            f'Waste={waste:,.1f} mm²  |  Min Clearance={cl_txt}'
            f"</text>"
        )

    # Fabric sheet rectangle
    lines.append(
        f'<rect x="{sx(0):.2f}" y="{sy(W):.2f}" width="{L:.2f}" height="{W:.2f}" '
        f'fill="#ffffff" stroke="#0f172a" stroke-width="4"/>'
    )

    # Grid lines (100 mm minor, 500 mm major)
    lines.append('<g id="grid" stroke-linecap="butt">')
    x = 100.0
    while x < L:
        major = (int(round(x)) % 500) == 0
        stroke = "#cbd5e1" if major else "#f1f5f9"
        sw = 2.0 if major else 1.0
        lines.append(
            f'  <line x1="{sx(x):.2f}" y1="{sy(0):.2f}" x2="{sx(x):.2f}" y2="{sy(W):.2f}" '
            f'stroke="{stroke}" stroke-width="{sw}"/>'
        )
        x += 100.0
    y = 100.0
    while y < W:
        major = (int(round(y)) % 500) == 0
        stroke = "#cbd5e1" if major else "#f1f5f9"
        sw = 2.0 if major else 1.0
        lines.append(
            f'  <line x1="{sx(0):.2f}" y1="{sy(y):.2f}" x2="{sx(L):.2f}" y2="{sy(y):.2f}" '
            f'stroke="{stroke}" stroke-width="{sw}"/>'
        )
        y += 100.0
    lines.append("</g>")

    # Rulers (X along bottom, Y along left, origin (0,0) bottom-left)
    lines.append('<g id="rulers">')
    x_step = 500.0 if L >= 2000 else 250.0
    x = 0.0
    while x <= L + 1e-6:
        lines.append(
            f'  <line x1="{sx(x):.2f}" y1="{sy(0):.2f}" x2="{sx(x):.2f}" y2="{sy(0) + 16:.2f}" '
            f'stroke="#334155" stroke-width="2.5"/>'
        )
        lines.append(
            f'  <text x="{sx(x):.2f}" y="{sy(0) + 52:.2f}" text-anchor="middle" class="tick">{x:.0f}</text>'
        )
        x += x_step

    y_step = 500.0 if W >= 1000 else 250.0
    y = 0.0
    while y <= W + 1e-6:
        lines.append(
            f'  <line x1="{sx(0) - 16:.2f}" y1="{sy(y):.2f}" x2="{sx(0):.2f}" y2="{sy(y):.2f}" '
            f'stroke="#334155" stroke-width="2.5"/>'
        )
        lines.append(
            f'  <text x="{sx(0) - 24:.2f}" y="{sy(y) + 10:.2f}" text-anchor="end" class="tick">{y:.0f}</text>'
        )
        y += y_step

    lines.append(
        f'  <text x="{sx(L * 0.5):.2f}" y="{sy(0) + 102:.2f}" text-anchor="middle" class="axis-label">X (mm) → [0 .. {L:.0f}]</text>'
    )
    lines.append(
        f'  <text x="52" y="{sy(W * 0.5):.2f}" text-anchor="middle" class="axis-label" '
        f'transform="rotate(-90 52 {sy(W * 0.5):.2f})">Y (mm) ↑ [0 .. {W:.0f}]</text>'
    )
    lines.append("</g>")

    # Pieces
    lines.append('<g id="placements">')
    for pl in output_data.get("placements", []):
        sid = int(pl.get("set_id", 1))
        pid = str(pl.get("piece_id", ""))
        spec = piece_map.get(pid)
        color = _set_color(sid)
        safe_title = html.escape(f"Set {sid} | {pid}")

        if spec and is_circle_piece(spec) and "center" in pl:
            cx, cy = float(pl["center"][0]), float(pl["center"][1])
            r = float(spec["radius"])
            lines.append(
                f'  <circle cx="{sx(cx):.3f}" cy="{sy(cy):.3f}" r="{r:.3f}" '
                f'fill="{color}" fill-opacity="0.28" stroke="{color}" stroke-width="2.2">'
                f"<title>{safe_title} (R={r:.1f}mm)</title></circle>"
            )
        elif "vertices" in pl:
            pts_str = " ".join(f"{sx(float(vx)):.3f},{sy(float(vy)):.3f}" for vx, vy in pl["vertices"])
            lines.append(
                f'  <polygon points="{pts_str}" '
                f'fill="{color}" fill-opacity="0.28" stroke="{color}" stroke-width="2.2" stroke-linejoin="round">'
                f"<title>{safe_title}</title></polygon>"
            )
    lines.append("</g>")

    # Tightest gap caliper if present
    tg = check_result.get("tightest_gap") if check_result else None
    if tg and "point_a" in tg and "point_b" in tg:
        pa = tg["point_a"]
        pb = tg["point_b"]
        lines.append('<g id="tightest-gap">')
        lines.append(
            f'  <line x1="{sx(pa[0]):.3f}" y1="{sy(pa[1]):.3f}" '
            f'x2="{sx(pb[0]):.3f}" y2="{sy(pb[1]):.3f}" '
            f'stroke="#f59e0b" stroke-width="2.5" stroke-dasharray="4 3"/>'
        )
        lines.append(
            f'  <circle cx="{sx(0.5 * (pa[0] + pb[0])):.3f}" cy="{sy(0.5 * (pa[1] + pb[1])):.3f}" '
            f'r="14" fill="none" stroke="#f59e0b" stroke-width="2.5"/>'
        )
        lines.append("</g>")

    # Error markers if any
    errs = check_result.get("errors", []) if check_result else []
    if errs:
        lines.append('<g id="errors">')
        for e in errs[:100]:
            loc = e.get("location")
            if isinstance(loc, (list, tuple)) and len(loc) == 2:
                ex, ey = sx(float(loc[0])), sy(float(loc[1]))
                lines.append(
                    f'  <circle cx="{ex:.2f}" cy="{ey:.2f}" r="22" '
                    f'fill="#ef4444" fill-opacity="0.25" stroke="#dc2626" stroke-width="4"/>'
                )
        lines.append("</g>")

    lines.append("</svg>")
    return "\n".join(lines)
