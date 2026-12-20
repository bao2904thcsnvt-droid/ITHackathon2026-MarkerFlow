#!/usr/bin/env python3
"""Exact Vector SVG Exporter for IT Hackathon 2026 (Fabric Cutting Layout).

Pure Python stdlib module designed for direct import by Web UI (`web/`) and
benchmark visualization pipelines.

Locked Public API:
    export_svg(
        input_data: dict,
        output_data: dict,
        color_mode: str = "set",
        show_grid: bool = True,
        show_clearance: bool = False,
    ) -> str

Coordinate Convention:
    Problem Y-axis points UP; SVG Y-axis points DOWN.
    Every point (x, y) on fabric [0, L] x [0, W] maps to SVG fabric coordinate:
        x_svg = x
        y_svg = W - y
    Circles are emitted strictly as native `<circle>` SVG elements (never polygonized).
"""

from __future__ import annotations

import argparse
import html
import json
import sys
from typing import Any

from checker.exact_checker import check_solution

# High-contrast, colorblind-friendly palette (20 distinct colors)
_PALETTE: list[str] = [
    "#2563EB",  # Blue
    "#DC2626",  # Red
    "#059669",  # Emerald
    "#D97706",  # Amber
    "#7C3AED",  # Violet
    "#0891B2",  # Cyan
    "#DB2777",  # Pink
    "#65A30D",  # Lime
    "#EA580C",  # Orange
    "#4F46E5",  # Indigo
    "#0D9488",  # Teal
    "#CA8A04",  # Yellow-Dark
    "#9333EA",  # Purple
    "#E11D48",  # Rose
    "#0284C7",  # Sky
    "#16A34A",  # Green
    "#B45309",  # Ochre
    "#6D28D9",  # Deep Violet
    "#BE123C",  # Crimson
    "#0F766E",  # Dark Teal
]


def _pick_color(key: Any, mapping: dict[Any, str]) -> str:
    if key not in mapping:
        mapping[key] = _PALETTE[len(mapping) % len(_PALETTE)]
    return mapping[key]


def _nice_step(span: float, target_ticks: int = 12) -> float:
    if span <= 0:
        return 100.0
    raw = span / max(1, target_ticks)
    for step in (10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 5000):
        if raw <= step:
            return float(step)
    return 5000.0


def _polygon_centroid(verts: list[tuple[float, float]]) -> tuple[float, float]:
    n = len(verts)
    if n == 0:
        return 0.0, 0.0
    a2 = 0.0
    cx = 0.0
    cy = 0.0
    x1, y1 = verts[n - 1]
    for x2, y2 in verts:
        cross = x1 * y2 - x2 * y1
        a2 += cross
        cx += (x1 + x2) * cross
        cy += (y1 + y2) * cross
        x1, y1 = x2, y2
    if abs(a2) > 1e-9:
        return cx / (3.0 * a2), cy / (3.0 * a2)
    return sum(v[0] for v in verts) / n, sum(v[1] for v in verts) / n


def export_svg(
    input_data: dict[str, Any],
    output_data: dict[str, Any],
    color_mode: str = "set",
    show_grid: bool = True,
    show_clearance: bool = False,
) -> str:
    """Render a layout solution to a self-contained, scaled SVG string.

    Args:
        input_data: Official problem input dict (`L`, `W`, `pieces`).
        output_data: Official solution output dict (`placements`).
        color_mode: `"set"` (color by `set_id`) or `"piece"` (color by `piece_id`).
        show_grid: Draw coordinate grid and axis rulers in millimetres.
        show_clearance: Overlay a 1.0 mm kerf halo (0.5 mm half-kerf stroke) around pieces.
    """
    if color_mode not in ("set", "piece"):
        raise ValueError(f"Unsupported color_mode '{color_mode}'. Use 'set' or 'piece'.")

    L = float(input_data["L"])
    W = float(input_data["W"])
    piece_specs: dict[str, dict[str, Any]] = {p["id"]: p for p in input_data.get("pieces", [])}

    report = check_solution(input_data, output_data)
    valid = report["valid"]
    n_sets = report["n"]
    raw_sets = report["raw_set_count"]
    wa = report["waste_area"]
    util_pct = report["utilization"] * 100.0
    min_cl = report["min_clearance_mm"]
    min_cl_str = "N/A" if min_cl is None else f"{min_cl:.4f} mm"

    # Layout chrome sized proportionally to fabric dimensions so small and large sheets both look crisp
    scale_ref = max(L, W, 100.0)
    margin_left = max(70.0, scale_ref * 0.045)
    margin_right = max(40.0, scale_ref * 0.025)
    margin_bottom = max(65.0, scale_ref * 0.042)
    header_h = max(95.0, scale_ref * 0.065)
    legend_h = max(48.0, scale_ref * 0.032)

    vb_w = margin_left + L + margin_right
    vb_h = header_h + W + margin_bottom + legend_h

    # Target pixel dimensions capped cleanly for browser/report embedding
    px_w = 1400
    px_h = max(360, int(round(px_w * (vb_h / vb_w))))

    font_title = max(14.0, scale_ref * 0.017)
    font_sub = max(10.0, scale_ref * 0.0115)
    font_axis = max(8.0, scale_ref * 0.0085)
    font_label = max(6.0, min(scale_ref * 0.007, W * 0.018))
    stroke_w = max(0.35, scale_ref * 0.00055)
    border_w = max(1.0, scale_ref * 0.0012)

    status_bg = "#DCFCE7" if valid else "#FEE2E2"
    status_fg = "#166534" if valid else "#991B1B"
    status_txt = "VALID" if valid else f"INVALID ({len(report['errors'])} errors)"

    parts: list[str] = []
    parts.append(
        f'<svg xmlns="http://www.w3.org/2000/svg" '
        f'width="{px_w}" height="{px_h}" '
        f'viewBox="0 0 {vb_w:.3f} {vb_h:.3f}" '
        f'data-fabric-l="{L:g}" data-fabric-w="{W:g}">'
    )
    parts.append(
        "<defs>"
        '<style>'
        'text { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; }'
        '.mono { font-family: ui-monospace, SFMono-Regular, Menlo, Consolas, monospace; }'
        "</style>"
        f'<clipPath id="fabric-clip"><rect x="0" y="0" width="{L:.6f}" height="{W:.6f}" /></clipPath>'
        "</defs>"
    )

    # Outer canvas background
    parts.append(f'<rect x="0" y="0" width="{vb_w:.3f}" height="{vb_h:.3f}" fill="#F8FAFC" />')

    # Header bar
    parts.append(
        f'<rect x="0" y="0" width="{vb_w:.3f}" height="{header_h * 0.88:.3f}" fill="#0F172A" />'
    )
    title_y = header_h * 0.36
    sub_y = header_h * 0.70
    parts.append(
        f'<text x="{margin_left:.2f}" y="{title_y:.2f}" fill="#F8FAFC" '
        f'font-size="{font_title:.2f}" font-weight="700">'
        f"IT Hackathon 2026 — Fabric Cutting Layout ({L:g} × {W:g} mm)</text>"
    )
    parts.append(
        f'<text x="{margin_left:.2f}" y="{sub_y:.2f}" fill="#CBD5E1" class="mono" '
        f'font-size="{font_sub:.2f}">'
        f"n = {n_sets} (raw={raw_sets})   |   "
        f"WA = {wa:,.2f} mm²   |   "
        f"Utilization = {util_pct:.2f}%   |   "
        f"Min Clearance = {min_cl_str}   |   "
        f"Color: {color_mode}</text>"
    )

    # Status pill on top-right
    pill_w = max(140.0, font_sub * (len(status_txt) * 0.68 + 3.0))
    pill_h = header_h * 0.42
    pill_x = vb_w - margin_right - pill_w
    pill_y = header_h * 0.22
    parts.append(
        f'<rect x="{pill_x:.2f}" y="{pill_y:.2f}" width="{pill_w:.2f}" height="{pill_h:.2f}" '
        f'rx="{pill_h * 0.45:.2f}" fill="{status_bg}" />'
    )
    parts.append(
        f'<text x="{pill_x + pill_w * 0.5:.2f}" y="{pill_y + pill_h * 0.66:.2f}" '
        f'text-anchor="middle" fill="{status_fg}" font-size="{font_sub:.2f}" font-weight="700">'
        f"{html.escape(status_txt)}</text>"
    )

    # Fabric group translated to (margin_left, header_h).
    # Inside this group, fabric (x, y) maps to SVG (x, W - y).
    parts.append(f'<g id="fabric-sheet" transform="translate({margin_left:.3f}, {header_h:.3f})">')
    parts.append(
        f'<rect x="0" y="0" width="{L:.6f}" height="{W:.6f}" '
        f'fill="#FFFFFF" stroke="#1E293B" stroke-width="{border_w:.3f}" />'
    )

    # Grid and axis labels
    if show_grid:
        step_x = _nice_step(L, 12)
        step_y = _nice_step(W, 6)
        grid_w = max(0.25, border_w * 0.45)
        parts.append('<g id="grid" stroke="#E2E8F0" stroke-dasharray="4 4">')
        gx = step_x
        while gx < L - 1e-6:
            parts.append(
                f'<line x1="{gx:.3f}" y1="0" x2="{gx:.3f}" y2="{W:.3f}" stroke-width="{grid_w:.3f}" />'
            )
            gx += step_x
        gy = step_y
        while gy < W - 1e-6:
            y_svg = W - gy
            parts.append(
                f'<line x1="0" y1="{y_svg:.3f}" x2="{L:.3f}" y2="{y_svg:.3f}" stroke-width="{grid_w:.3f}" />'
            )
            gy += step_y
        parts.append("</g>")

        # Axis ticks & labels
        parts.append(f'<g id="axes" fill="#475569" font-size="{font_axis:.2f}" class="mono">')
        tick_x = 0.0
        while tick_x <= L + 1e-6:
            parts.append(
                f'<text x="{tick_x:.2f}" y="{W + font_axis * 1.65:.2f}" text-anchor="middle">{tick_x:g}</text>'
            )
            tick_x += step_x
        if abs((tick_x - step_x) - L) > step_x * 0.25:
            parts.append(
                f'<text x="{L:.2f}" y="{W + font_axis * 1.65:.2f}" text-anchor="middle">{L:g}</text>'
            )
        tick_y = 0.0
        while tick_y <= W + 1e-6:
            y_svg = W - tick_y
            parts.append(
                f'<text x="{-font_axis * 0.7:.2f}" y="{y_svg + font_axis * 0.35:.2f}" text-anchor="end">{tick_y:g}</text>'
            )
            tick_y += step_y
        if abs((tick_y - step_y) - W) > step_y * 0.25:
            parts.append(
                f'<text x="{-font_axis * 0.7:.2f}" y="{font_axis * 0.35:.2f}" text-anchor="end">{W:g}</text>'
            )
        parts.append(
            f'<text x="{L * 0.5:.2f}" y="{W + font_axis * 3.3:.2f}" text-anchor="middle" '
            f'fill="#334155" font-weight="600">Length L (mm) →</text>'
        )
        parts.append(
            f'<text x="{-margin_left * 0.68:.2f}" y="{W * 0.5:.2f}" text-anchor="middle" '
            f'fill="#334155" font-weight="600" '
            f'transform="rotate(-90 {-margin_left * 0.68:.2f} {W * 0.5:.2f})">Width W (mm) →</text>'
        )
        parts.append("</g>")

    # Pieces rendering
    color_map: dict[Any, str] = {}
    placements = output_data.get("placements", []) if isinstance(output_data, dict) else []

    if show_clearance:
        parts.append('<g id="clearance-halos" fill="none" stroke="#F59E0B" stroke-opacity="0.45" stroke-linejoin="round">')
        for item in placements:
            if not isinstance(item, dict):
                continue
            pid = item.get("piece_id")
            spec = piece_specs.get(pid)
            if spec is None:
                continue
            if "radius" in spec and isinstance(item.get("center"), (list, tuple)) and len(item["center"]) == 2:
                cx = float(item["center"][0])
                cy_svg = W - float(item["center"][1])
                r = float(spec["radius"]) + 0.5
                parts.append(f'<circle cx="{cx:.4f}" cy="{cy_svg:.4f}" r="{r:.4f}" stroke-width="1.0" />')
            elif isinstance(item.get("vertices"), list) and len(item["vertices"]) >= 3:
                pts_str = " ".join(
                    f"{float(v[0]):.4f},{W - float(v[1]):.4f}" for v in item["vertices"]
                )
                parts.append(f'<polygon points="{pts_str}" stroke-width="1.0" />')
        parts.append("</g>")

    parts.append('<g id="pieces">')
    for idx, item in enumerate(placements):
        if not isinstance(item, dict):
            continue
        sid = item.get("set_id", "?")
        pid = item.get("piece_id", "?")
        spec = piece_specs.get(pid)
        ckey = sid if color_mode == "set" else pid
        color = _pick_color(ckey, color_map)
        title_txt = html.escape(f"#{idx} set={sid} piece={pid}")

        if spec is not None and "radius" in spec and isinstance(item.get("center"), (list, tuple)) and len(item["center"]) == 2:
            cx = float(item["center"][0])
            cy = float(item["center"][1])
            cy_svg = W - cy
            r = float(spec["radius"])
            parts.append(
                f'<circle cx="{cx:.6f}" cy="{cy_svg:.6f}" r="{r:.6f}" '
                f'fill="{color}" fill-opacity="0.32" stroke="{color}" stroke-width="{stroke_w:.3f}" '
                f'data-set-id="{html.escape(str(sid))}" data-piece-id="{html.escape(str(pid))}">'
                f"<title>{title_txt}</title></circle>"
            )
            if r >= font_label * 1.1:
                parts.append(
                    f'<text x="{cx:.3f}" y="{cy_svg + font_label * 0.35:.3f}" '
                    f'text-anchor="middle" fill="#0F172A" font-size="{font_label:.2f}" '
                    f'font-weight="600" pointer-events="none">{html.escape(f"S{sid}:{pid}")}</text>'
                )
        elif isinstance(item.get("vertices"), list) and len(item["vertices"]) >= 3:
            verts_raw = [(float(v[0]), float(v[1])) for v in item["vertices"]]
            pts_str = " ".join(f"{vx:.6f},{W - vy:.6f}" for vx, vy in verts_raw)
            parts.append(
                f'<polygon points="{pts_str}" '
                f'fill="{color}" fill-opacity="0.32" stroke="{color}" '
                f'stroke-width="{stroke_w:.3f}" stroke-linejoin="round" '
                f'data-set-id="{html.escape(str(sid))}" data-piece-id="{html.escape(str(pid))}">'
                f"<title>{title_txt}</title></polygon>"
            )
            xs = [v[0] for v in verts_raw]
            ys = [v[1] for v in verts_raw]
            bw = max(xs) - min(xs)
            bh = max(ys) - min(ys)
            if bw >= font_label * 2.5 and bh >= font_label * 1.5:
                gx, gy = _polygon_centroid(verts_raw)
                parts.append(
                    f'<text x="{gx:.3f}" y="{W - gy + font_label * 0.35:.3f}" '
                    f'text-anchor="middle" fill="#0F172A" font-size="{font_label:.2f}" '
                    f'font-weight="600" pointer-events="none">{html.escape(f"S{sid}:{pid}")}</text>'
                )
    parts.append("</g>")

    # Highlight error locations if layout is invalid
    err_locs = [e for e in report["errors"] if e.get("location") is not None]
    if err_locs:
        r_mark = max(6.0, scale_ref * 0.0065)
        parts.append('<g id="violations">')
        for e in err_locs[:100]:
            ex, ey = float(e["location"][0]), float(e["location"][1])
            ey_svg = W - ey
            msg = html.escape(f"[{e['code']}] {e['message']}")
            parts.append(
                f'<circle cx="{ex:.3f}" cy="{ey_svg:.3f}" r="{r_mark:.3f}" '
                f'fill="#EF4444" fill-opacity="0.25" stroke="#DC2626" stroke-width="{border_w * 1.1:.3f}">'
                f"<title>{msg}</title></circle>"
            )
            parts.append(
                f'<line x1="{ex - r_mark:.3f}" y1="{ey_svg - r_mark:.3f}" '
                f'x2="{ex + r_mark:.3f}" y2="{ey_svg + r_mark:.3f}" '
                f'stroke="#DC2626" stroke-width="{border_w * 0.9:.3f}" />'
            )
            parts.append(
                f'<line x1="{ex - r_mark:.3f}" y1="{ey_svg + r_mark:.3f}" '
                f'x2="{ex + r_mark:.3f}" y2="{ey_svg - r_mark:.3f}" '
                f'stroke="#DC2626" stroke-width="{border_w * 0.9:.3f}" />'
            )
        parts.append("</g>")

    # Re-draw fabric boundary crisp on top
    parts.append(
        f'<rect x="0" y="0" width="{L:.6f}" height="{W:.6f}" '
        f'fill="none" stroke="#0F172A" stroke-width="{border_w:.3f}" />'
    )
    parts.append("</g>")  # end #fabric-sheet

    # Compact legend footer
    legend_y = header_h + W + margin_bottom + legend_h * 0.35
    parts.append(f'<g id="legend" font-size="{font_axis:.2f}" fill="#334155">')
    lx = margin_left
    swatch = font_axis * 1.1
    prefix = "Set " if color_mode == "set" else ""
    max_items = 18
    shown_keys = list(color_map.keys())[:max_items]
    for key in shown_keys:
        col = color_map[key]
        label = f"{prefix}{key}"
        item_w = swatch * 1.6 + len(label) * font_axis * 0.62 + font_axis * 1.4
        if lx + item_w > vb_w - margin_right:
            break
        parts.append(
            f'<rect x="{lx:.2f}" y="{legend_y - swatch * 0.85:.2f}" width="{swatch:.2f}" height="{swatch:.2f}" '
            f'rx="2" fill="{col}" fill-opacity="0.55" stroke="{col}" stroke-width="1" />'
        )
        parts.append(
            f'<text x="{lx + swatch * 1.45:.2f}" y="{legend_y:.2f}">{html.escape(label)}</text>'
        )
        lx += item_w
    if len(color_map) > len(shown_keys):
        parts.append(
            f'<text x="{lx:.2f}" y="{legend_y:.2f}" fill="#64748B">+{len(color_map) - len(shown_keys)} more</text>'
        )
    parts.append("</g>")
    parts.append("</svg>")
    return "\n".join(parts)


def _main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Export IT Hackathon 2026 layout JSON to SVG.")
    parser.add_argument("--input", required=True, help="Path to problem input JSON.")
    parser.add_argument("--output", required=True, help="Path to solver output JSON.")
    parser.add_argument("--out-svg", required=True, help="Destination SVG file path.")
    parser.add_argument("--color-mode", choices=["set", "piece"], default="set")
    parser.add_argument("--no-grid", action="store_true", help="Disable coordinate grid.")
    parser.add_argument("--show-clearance", action="store_true", help="Show 1 mm clearance halo.")
    args = parser.parse_args(argv)

    with open(args.input, "r", encoding="utf-8") as f:
        input_data = json.load(f)
    with open(args.output, "r", encoding="utf-8") as f:
        output_data = json.load(f)

    svg = export_svg(
        input_data,
        output_data,
        color_mode=args.color_mode,
        show_grid=not args.no_grid,
        show_clearance=args.show_clearance,
    )
    with open(args.out_svg, "w", encoding="utf-8") as f:
        f.write(svg)
    return 0


if __name__ == "__main__":
    sys.exit(_main())
