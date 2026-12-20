#!/usr/bin/env python3
"""Baseline mock solver implementing the locked Core Solver CLI contract.

Used to test `benchmark/run_benchmark.py` and the SVG/checker pipeline end-to-end
before merging Quân's production C++ solver from `core/`.

CLI Contract:
    python tests/mock_solver.py \
        --input <in.json> \
        --output <out.json> \
        --time-limit <sec> \
        --threads <N> \
        --seed <S> \
        --strategy <auto|fast|block|gls> \
        --progress-jsonl <path>
"""

from __future__ import annotations

import argparse
import json
import math
import pathlib
import random
import sys
import time
from typing import Any

SAFETY_GAP = 1.05  # strictly > 1.0 mm kerf for guaranteed vector validity


def _rotate_verts(verts: list[tuple[float, float]], angle_rad: float) -> list[tuple[float, float]]:
    c = math.cos(angle_rad)
    s = math.sin(angle_rad)
    return [(c * x - s * y, s * x + c * y) for x, y in verts]


def _bbox(verts: list[tuple[float, float]]) -> tuple[float, float, float, float]:
    xs = [p[0] for p in verts]
    ys = [p[1] for p in verts]
    return min(xs), min(ys), max(xs), max(ys)


def _piece_area(spec: dict[str, Any]) -> float:
    if "radius" in spec:
        r = float(spec["radius"])
        return math.pi * r * r
    verts = spec["vertices"]
    n = len(verts)
    s = 0.0
    for i in range(n):
        x1, y1 = verts[i]
        x2, y2 = verts[(i + 1) % n]
        s += x1 * y2 - x2 * y1
    return 0.5 * abs(s)


def _prepare_piece_orientations(
    spec: dict[str, Any],
    L: float,
    W: float,
) -> list[tuple[float, float, list[tuple[float, float]], bool, float]]:
    """Return candidate normalized shapes: (bw, bh, normalized_verts_at_0_0, is_circle, radius)."""
    if "radius" in spec:
        r = float(spec["radius"])
        d = 2.0 * r
        if d <= L and d <= W:
            return [(d, d, [], True, r)]
        return []

    raw = [(float(x), float(y)) for x, y in spec["vertices"]]
    # Try axis-aligned 0/90 first; if neither fits, try finer angles (handles diagonal-only bars!)
    angles_deg = [0.0, 90.0]
    candidates: list[tuple[float, float, list[tuple[float, float]], bool, float]] = []

    def try_angles(deg_list: list[float]) -> None:
        for deg in deg_list:
            rv = _rotate_verts(raw, math.radians(deg))
            x0, y0, x1, y1 = _bbox(rv)
            bw, bh = x1 - x0, y1 - y0
            if bw <= L and bh <= W:
                norm = [(x - x0, y - y0) for x, y in rv]
                candidates.append((bw, bh, norm, False, 0.0))

    try_angles(angles_deg)
    if not candidates:
        try_angles([15.0, 30.0, 45.0, 60.0, 75.0, 120.0, 135.0, 150.0])

    # Sort by minimal height (good for shelf packing), then minimal bbox area
    candidates.sort(key=lambda c: (c[1], c[0] * c[1]))
    return candidates


def solve_mock(
    input_data: dict[str, Any],
    time_limit: float = 10.0,
    seed: int = 42,
    strategy: str = "auto",
    progress_path: pathlib.Path | None = None,
) -> dict[str, Any]:
    t0 = time.perf_counter()
    L = float(input_data["L"])
    W = float(input_data["W"])
    pieces_spec = input_data["pieces"]
    fabric_area = L * W
    set_area = sum(int(p["quantity"]) * _piece_area(p) for p in pieces_spec)

    # Expand 1 complete set of pieces with precomputed orientations
    unit_items: list[tuple[str, list[tuple[float, float, list[tuple[float, float]], bool, float]]]] = []
    for p in pieces_spec:
        cands = _prepare_piece_orientations(p, L, W)
        if not cands:
            # Even 1 piece cannot fit on fabric -> optimal n = 0
            if progress_path is not None:
                _append_progress(progress_path, t0, 0, fabric_area, 0.0, strategy)
            return {"placements": []}
        for _ in range(int(p["quantity"])):
            unit_items.append((p["id"], cands))

    # Sort items inside each set by descending height (First-Fit Decreasing Height shelf heuristic)
    rng = random.Random(seed)
    if strategy == "fast":
        unit_items.sort(key=lambda it: it[1][0][1], reverse=True)
    else:
        unit_items.sort(key=lambda it: (it[1][0][1], it[1][0][0], rng.random() * 1e-6), reverse=True)

    # Shelves: list of [y_bottom, shelf_height, cursor_x]
    shelves: list[list[float]] = []
    used_y = 0.0
    placements: list[dict[str, Any]] = []
    set_id = 0

    def try_place_piece(
        cands: list[tuple[float, float, list[tuple[float, float]], bool, float]],
        tmp_shelves: list[list[float]],
        tmp_used_y: float,
    ) -> tuple[bool, float, float, tuple[float, float, list[tuple[float, float]], bool, float] | None, float]:
        # Try placing into existing shelves first (best height fit)
        best_choice = None
        for cand in cands:
            bw, bh, _, _, _ = cand
            for s_idx, (sy, sh, sx) in enumerate(tmp_shelves):
                if bh <= sh + 1e-9:
                    px = 0.0 if sx == 0.0 else sx + SAFETY_GAP
                    if px + bw <= L:
                        waste_h = sh - bh
                        if best_choice is None or waste_h < best_choice[0]:
                            best_choice = (waste_h, s_idx, px, sy, cand)
            if best_choice is not None:
                break

        if best_choice is not None:
            _, s_idx, px, sy, cand = best_choice
            tmp_shelves[s_idx][2] = px + cand[0]
            return True, px, sy, cand, tmp_used_y

        # Otherwise open a new shelf using the orientation with smallest height that fits width L
        for cand in cands:
            bw, bh, _, _, _ = cand
            new_y = 0.0 if tmp_used_y == 0.0 else tmp_used_y + SAFETY_GAP
            if bw <= L and new_y + bh <= W:
                tmp_shelves.append([new_y, bh, bw])
                return True, 0.0, new_y, cand, new_y + bh

        return False, 0.0, 0.0, None, tmp_used_y

    # Keep packing complete sets until no more complete set fits or time limit approaches
    max_possible = int(math.floor(fabric_area / set_area)) if set_area > 0 else 0
    cap_sets = min(max_possible, 500)

    while set_id < cap_sets:
        if time.perf_counter() - t0 > max(0.05, time_limit * 0.85):
            break

        tmp_shelves = [s[:] for s in shelves]
        tmp_used_y = used_y
        set_placements: list[dict[str, Any]] = []
        next_sid = set_id + 1
        ok_all = True

        for pid, cands in unit_items:
            ok, px, py, chosen, tmp_used_y = try_place_piece(cands, tmp_shelves, tmp_used_y)
            if not ok or chosen is None:
                ok_all = False
                break
            _, _, norm_verts, is_circle, radius = chosen
            if is_circle:
                set_placements.append({
                    "set_id": next_sid,
                    "piece_id": pid,
                    "center": [round(px + radius, 9), round(py + radius, 9)],
                })
            else:
                set_placements.append({
                    "set_id": next_sid,
                    "piece_id": pid,
                    "vertices": [[round(px + vx, 9), round(py + vy, 9)] for vx, vy in norm_verts],
                })

        if not ok_all:
            break

        shelves = tmp_shelves
        used_y = tmp_used_y
        placements.extend(set_placements)
        set_id = next_sid

        if progress_path is not None:
            wa = fabric_area - set_id * set_area
            util = (set_id * set_area) / fabric_area if fabric_area > 0 else 0.0
            _append_progress(progress_path, t0, set_id, wa, util, strategy)

    if set_id == 0 and progress_path is not None:
        _append_progress(progress_path, t0, 0, fabric_area, 0.0, strategy)

    return {"placements": placements}


def _append_progress(
    path: pathlib.Path,
    t0: float,
    n_sets: int,
    waste_area: float,
    utilization: float,
    strategy: str,
) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    rec = {
        "elapsed_sec": round(time.perf_counter() - t0, 6),
        "n": n_sets,
        "waste_area": round(waste_area, 4),
        "utilization": round(utilization, 6),
        "strategy": strategy,
    }
    with open(path, "a", encoding="utf-8") as f:
        f.write(json.dumps(rec) + "\n")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Mock shelf-packing solver for pipeline validation.")
    parser.add_argument("--input", required=True, help="Input JSON path.")
    parser.add_argument("--output", required=True, help="Output JSON path.")
    parser.add_argument("--time-limit", type=float, default=10.0, help="Time budget in seconds.")
    parser.add_argument("--threads", type=int, default=1, help="Worker thread count (accepted per contract).")
    parser.add_argument("--seed", type=int, default=42, help="Random seed.")
    parser.add_argument("--strategy", choices=["auto", "fast", "block", "gls"], default="auto")
    parser.add_argument("--progress-jsonl", default=None, help="Optional JSONL progress output path.")
    args = parser.parse_args(argv)

    with open(args.input, "r", encoding="utf-8") as f:
        input_data = json.load(f)

    prog_path = pathlib.Path(args.progress_jsonl) if args.progress_jsonl else None
    if prog_path is not None and prog_path.exists():
        prog_path.unlink()

    solution = solve_mock(
        input_data,
        time_limit=args.time_limit,
        seed=args.seed,
        strategy=args.strategy,
        progress_path=prog_path,
    )

    out_path = pathlib.Path(args.output)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "w", encoding="utf-8") as f:
        json.dump(solution, f, ensure_ascii=False, separators=(",", ":"))
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
