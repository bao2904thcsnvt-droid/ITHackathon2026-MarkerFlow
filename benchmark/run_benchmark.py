#!/usr/bin/env python3
"""Automated Benchmark Harness for IT Hackathon 2026 (Fabric Cutting Layout).

Pure Python stdlib runner. Invokes any solver adhering to the locked CLI contract,
verifies every output using the Exact Vector Checker (C++20 binary and/or Python),
enforces strict competition timeout/validity scoring (WA = L*W on failure/timeout),
and produces:
  - results.csv
  - summary.json
  - report.md
  - charts/utilization_bar.svg & charts/runtime_bar.svg
  - svg_samples/*.svg (rendered via checker/svg_export.py)
"""

from __future__ import annotations

import argparse
import csv
import datetime as dt
import html
import json
import math
import pathlib
import shlex
import statistics
import subprocess
import sys
import time
from typing import Any

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from checker.exact_checker import check_solution
from checker.svg_export import export_svg

DEFAULT_CPP_BIN = REPO_ROOT / "build" / ("checker_bin.exe" if sys.platform.startswith("win") else "checker_bin")


def _resolve_subset_files(subset_arg: str, data_root: str | None) -> tuple[str, list[pathlib.Path]]:
    p = pathlib.Path(subset_arg)
    if not p.is_absolute():
        p = (REPO_ROOT / p).resolve()
    if not p.exists():
        raise FileNotFoundError(f"Subset path does not exist: {p}")

    if p.is_dir():
        files = sorted(p.glob("*.json"))
        files = [f for f in files if f.name != "manifest.json"]
        return p.name, files

    # Single JSON file: could be a subset descriptor, synthetic manifest, or single problem input
    data = json.loads(p.read_text(encoding="utf-8"))
    if isinstance(data, dict) and "files" in data and isinstance(data["files"], list):
        base = pathlib.Path(data_root) if data_root else (REPO_ROOT / data.get("data_dir", "data/ITHackathon/train"))
        if not base.is_absolute():
            base = (REPO_ROOT / base).resolve()
        files = [base / fname for fname in data["files"]]
        return str(data.get("name", p.stem)), files

    if isinstance(data, dict) and "cases" in data and isinstance(data["cases"], list):
        base = pathlib.Path(data_root) if data_root else p.parent
        if not base.is_absolute():
            base = (REPO_ROOT / base).resolve()
        files = [base / entry["file"] for entry in data["cases"]]
        return str(data.get("suite", p.stem)).lower().replace(" ", "_"), files

    if isinstance(data, dict) and "L" in data and "W" in data and "pieces" in data:
        return p.stem, [p]

    raise ValueError(f"Unrecognized subset/manifest format in {p}")


def _run_cpp_checker(cpp_bin: pathlib.Path, in_path: pathlib.Path, out_path: pathlib.Path) -> dict[str, Any]:
    proc = subprocess.run(
        [str(cpp_bin), "--input", str(in_path), "--output", str(out_path), "--json"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode not in (0, 1):
        raise RuntimeError(f"C++ checker error (code {proc.returncode}): {proc.stderr.strip()}")
    return json.loads(proc.stdout)


def _check_parity(py_res: dict[str, Any], cpp_res: dict[str, Any]) -> str | None:
    if py_res["valid"] != cpp_res["valid"]:
        return f"valid mismatch: py={py_res['valid']} cpp={cpp_res['valid']}"
    if py_res["n"] != cpp_res["n"]:
        return f"n mismatch: py={py_res['n']} cpp={cpp_res['n']}"
    if abs(py_res["waste_area"] - cpp_res["waste_area"]) > 1e-4:
        return f"waste_area mismatch: py={py_res['waste_area']} cpp={cpp_res['waste_area']}"
    if len(py_res["errors"]) != len(cpp_res["errors"]):
        return f"error count mismatch: py={len(py_res['errors'])} cpp={len(cpp_res['errors'])}"
    return None


def _compute_input_meta(input_data: dict[str, Any]) -> tuple[float, float, int]:
    L = float(input_data["L"])
    W = float(input_data["W"])
    fabric_area = L * W
    set_area = 0.0
    for pc in input_data["pieces"]:
        qty = int(pc["quantity"])
        if "radius" in pc and pc["radius"] is not None:
            r = float(pc["radius"])
            set_area += qty * math.pi * r * r
        else:
            verts = pc["vertices"]
            m = len(verts)
            s = 0.0
            for i in range(m):
                x1, y1 = verts[i]
                x2, y2 = verts[(i + 1) % m]
                s += x1 * y2 - x2 * y1
            set_area += qty * 0.5 * abs(s)
    n_max = int(math.floor(fabric_area / set_area)) if set_area > 0 else 0
    return fabric_area, set_area, n_max


def _svg_bar_chart(
    title: str,
    subtitle: str,
    rows: list[tuple[str, float, str]],
    ylabel: str,
    ymax: float | None = None,
    suffix: str = "%",
) -> str:
    w = max(960, min(1600, 140 + len(rows) * 26))
    h = 440
    ox, oy = 78.0, 74.0
    pw = w - ox - 36.0
    ph = 260.0
    vals = [r[1] for r in rows] or [0.0]
    y_top = ymax if ymax is not None else max(1e-6, max(vals) * 1.15)
    mean_v = statistics.fmean(vals)

    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
        '<style>text { font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif; } .mono { font-family: ui-monospace, Consolas, monospace; }</style>',
        f'<rect width="{w}" height="{h}" fill="#FFFFFF" stroke="#E2E8F0" />',
        f'<text x="24" y="30" font-size="17" font-weight="700" fill="#0F172A">{html.escape(title)}</text>',
        f'<text x="24" y="50" font-size="12" fill="#475569">{html.escape(subtitle)}</text>',
        f'<rect x="{ox:.1f}" y="{oy:.1f}" width="{pw:.1f}" height="{ph:.1f}" fill="#F8FAFC" stroke="#CBD5E1" />',
    ]

    for k in range(5):
        gy = oy + ph - ph * (k / 4.0)
        gv = y_top * (k / 4.0)
        parts.append(f'<line x1="{ox:.1f}" y1="{gy:.1f}" x2="{ox + pw:.1f}" y2="{gy:.1f}" stroke="#E2E8F0" stroke-dasharray="3 3" />')
        parts.append(f'<text x="{ox - 8:.1f}" y="{gy + 4:.1f}" text-anchor="end" font-size="10" fill="#64748B" class="mono">{gv:.1f}{html.escape(suffix)}</text>')

    bw = pw / max(1, len(rows))
    for i, (label, val, color) in enumerate(rows):
        bh = min(ph, max(0.0, (val / y_top) * ph))
        bx = ox + i * bw + max(1.0, bw * 0.14)
        bar_w = max(2.0, bw * 0.72)
        by = oy + ph - bh
        parts.append(
            f'<rect x="{bx:.2f}" y="{by:.2f}" width="{bar_w:.2f}" height="{bh:.2f}" '
            f'fill="{color}" fill-opacity="0.86" rx="1.5"><title>{html.escape(label)}: {val:.3f}{html.escape(suffix)}</title></rect>'
        )
        if len(rows) <= 55:
            tx = bx + bar_w * 0.5
            ty = oy + ph + 10.0
            short_lbl = label.replace(".json", "").replace("set_000", "s").replace("syn_", "")
            parts.append(
                f'<text x="{tx:.1f}" y="{ty:.1f}" text-anchor="end" font-size="9" fill="#475569" '
                f'class="mono" transform="rotate(-55 {tx:.1f} {ty:.1f})">{html.escape(short_lbl)}</text>'
            )

    # Mean line
    my = oy + ph - min(ph, (mean_v / y_top) * ph)
    parts.append(f'<line x1="{ox:.1f}" y1="{my:.2f}" x2="{ox + pw:.1f}" y2="{my:.2f}" stroke="#DC2626" stroke-width="1.6" stroke-dasharray="5 3" />')
    parts.append(
        f'<text x="{ox + pw - 6:.1f}" y="{max(oy + 14.0, my - 6.0):.1f}" text-anchor="end" '
        f'font-size="11" font-weight="600" fill="#DC2626" class="mono">Mean = {mean_v:.2f}{html.escape(suffix)}</text>'
    )
    parts.append(
        f'<text x="20" y="{oy + ph * 0.5:.1f}" text-anchor="middle" font-size="12" font-weight="600" '
        f'fill="#334155" transform="rotate(-90 20 {oy + ph * 0.5:.1f})">{html.escape(ylabel)}</text>'
    )
    parts.append("</svg>")
    return "\n".join(parts)


def _split_solver_cmd(cmd_str: str) -> list[str]:
    # On Windows, posix=False preserves backslashes in paths like C:\msys64\...
    parts = shlex.split(cmd_str, posix=(not sys.platform.startswith("win")))
    return [p.strip('"').strip("'") for p in parts]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Automated benchmark harness for IT Hackathon 2026.")
    parser.add_argument(
        "--solver-cmd",
        required=True,
        help='Solver command prefix, e.g. "C:/msys64/ucrt64/bin/python.exe tests/mock_solver.py" or "./build/solver.exe"',
    )
    parser.add_argument(
        "--subset",
        default="benchmark/subsets/representative_50.json",
        help="Path to subset JSON, synthetic manifest.json, directory of inputs, or single input JSON.",
    )
    parser.add_argument("--data-root", default=None, help="Override base directory for subset files.")
    parser.add_argument("--time-limit", type=float, default=10.0, help="Per-instance time limit in seconds (competition max: 120).")
    parser.add_argument("--threads", type=int, default=1, help="Threads flag forwarded to solver.")
    parser.add_argument("--seed", type=int, default=42, help="Seed flag forwarded to solver.")
    parser.add_argument("--strategy", choices=["auto", "fast", "block", "gls"], default="auto")
    parser.add_argument("--rotation-mode", choices=["free", "ortho90"], default="free")
    parser.add_argument("--checker-mode", choices=["cpp", "python", "both"], default="both")
    parser.add_argument("--cpp-bin", default=str(DEFAULT_CPP_BIN), help="Path to C++20 checker_bin executable.")
    parser.add_argument("--out-dir", default=None, help="Directory to store CSV/JSON/MD/SVG outputs.")
    parser.add_argument("--export-svg-top", type=int, default=5, help="Number of sample layout SVGs to export.")
    parser.add_argument("--max-files", type=int, default=0, help="Limit number of files (0 = all).")
    args = parser.parse_args(argv)

    subset_name, files = _resolve_subset_files(args.subset, args.data_root)
    if args.max_files > 0:
        files = files[: args.max_files]
    if not files:
        raise ValueError("Resolved file list is empty.")

    cpp_bin = pathlib.Path(args.cpp_bin)
    checker_mode = args.checker_mode
    if checker_mode in ("cpp", "both") and not cpp_bin.exists():
        print(f"[WARN] C++ checker binary not found at {cpp_bin}; falling back to Python checker.", file=sys.stderr)
        checker_mode = "python"

    ts = dt.datetime.now().strftime("%Y%m%d_%H%M%S")
    out_dir = pathlib.Path(args.out_dir) if args.out_dir else (REPO_ROOT / "benchmark" / "runs" / f"{ts}_{subset_name}")
    if not out_dir.is_absolute():
        out_dir = (REPO_ROOT / out_dir).resolve()
    solutions_dir = out_dir / "solutions"
    progress_dir = out_dir / "progress"
    charts_dir = out_dir / "charts"
    svgs_dir = out_dir / "svg_samples"
    for d in (out_dir, solutions_dir, progress_dir, charts_dir, svgs_dir):
        d.mkdir(parents=True, exist_ok=True)

    solver_argv = _split_solver_cmd(args.solver_cmd)
    rows: list[dict[str, Any]] = []
    parity_mismatches = 0
    hard_kill_timeout = args.time_limit + 2.0

    print(f"Benchmarking {len(files)} files ({subset_name}) | strategy={args.strategy} | limit={args.time_limit}s | checker={checker_mode}")
    run_t0 = time.perf_counter()

    for idx, in_path in enumerate(files, 1):
        input_data = json.loads(in_path.read_text(encoding="utf-8"))
        fabric_area, set_area, n_max = _compute_input_meta(input_data)

        out_path = solutions_dir / f"{in_path.stem}.out.json"
        prog_path = progress_dir / f"{in_path.stem}.progress.jsonl"
        if out_path.exists():
            out_path.unlink()
        if prog_path.exists():
            prog_path.unlink()

        cmd = [
            *solver_argv,
            "--input", str(in_path),
            "--output", str(out_path),
            "--time-limit", f"{args.time_limit:g}",
            "--threads", str(args.threads),
            "--seed", str(args.seed),
            "--strategy", args.strategy,
            "--progress-jsonl", str(prog_path),
        ]
        if args.rotation_mode != "free":
            cmd.extend(["--rotation-mode", args.rotation_mode])

        status = "VALID"
        err_msg = ""
        t_start = time.perf_counter()
        timed_out = False
        crashed = False

        try:
            proc = subprocess.run(
                cmd,
                cwd=str(REPO_ROOT),
                capture_output=True,
                text=True,
                timeout=hard_kill_timeout,
                check=False,
            )
            runtime_sec = time.perf_counter() - t_start
            if runtime_sec > args.time_limit:
                timed_out = True
            elif proc.returncode != 0:
                crashed = True
                err_msg = (proc.stderr or proc.stdout or f"exit code {proc.returncode}").strip()[:240]
        except subprocess.TimeoutExpired:
            runtime_sec = time.perf_counter() - t_start
            timed_out = True
            err_msg = f"Exceeded hard timeout ({hard_kill_timeout:.1f}s)"

        check_ms = 0.0
        n_scored = 0
        raw_sets = 0
        waste_area = fabric_area
        utilization = 0.0
        min_clearance: float | None = None
        max_rigid_err = 0.0
        error_count = 0

        if timed_out:
            status = "TIMEOUT"
            if not err_msg:
                err_msg = f"Runtime {runtime_sec:.3f}s > limit {args.time_limit:.3f}s"
        elif crashed:
            status = "CRASH"
        elif not out_path.exists():
            status = "NO_OUTPUT"
            err_msg = "Solver exited 0 without creating output JSON."
        else:
            try:
                t_chk0 = time.perf_counter()
                if checker_mode == "cpp":
                    chk = _run_cpp_checker(cpp_bin, in_path, out_path)
                elif checker_mode == "python":
                    output_data = json.loads(out_path.read_text(encoding="utf-8"))
                    chk = check_solution(input_data, output_data, rotation_mode=args.rotation_mode)
                else:
                    cpp_chk = _run_cpp_checker(cpp_bin, in_path, out_path)
                    output_data = json.loads(out_path.read_text(encoding="utf-8"))
                    py_chk = check_solution(input_data, output_data, rotation_mode=args.rotation_mode)
                    mismatch = _check_parity(py_chk, cpp_chk)
                    if mismatch is not None:
                        parity_mismatches += 1
                        err_msg = f"CHECKER_PARITY_MISMATCH: {mismatch}"
                    chk = py_chk if args.rotation_mode != "free" else cpp_chk
                check_ms = (time.perf_counter() - t_chk0) * 1000.0

                raw_sets = int(chk["raw_set_count"])
                min_clearance = chk["min_clearance_mm"]
                max_rigid_err = float(chk["max_rigid_error_mm"])
                error_count = len(chk["errors"])

                if chk["valid"]:
                    status = "VALID"
                    n_scored = int(chk["n"])
                    waste_area = float(chk["waste_area"])
                    utilization = float(chk["utilization"])
                else:
                    status = "INVALID"
                    n_scored = 0
                    waste_area = fabric_area
                    utilization = 0.0
                    if chk["errors"]:
                        e0 = chk["errors"][0]
                        err_msg = f"[{e0['code']}] {e0['message']}"
            except Exception as ex:
                status = "INVALID"
                err_msg = f"Malformed output JSON or checker exception: {ex}"

        n_ratio = (n_scored / n_max) if n_max > 0 else (1.0 if (status == "VALID" and n_scored == 0) else 0.0)
        rows.append({
            "file": in_path.name,
            "input_path": str(in_path),
            "output_path": str(out_path) if out_path.exists() else "",
            "status": status,
            "n": n_scored,
            "raw_set_count": raw_sets,
            "n_max_ub": n_max,
            "n_efficiency": round(n_ratio, 5),
            "fabric_area_mm2": round(fabric_area, 3),
            "set_area_mm2": round(set_area, 3),
            "waste_area_mm2": round(waste_area, 3),
            "utilization": round(utilization, 6),
            "runtime_sec": round(runtime_sec, 6),
            "checker_ms": round(check_ms, 3),
            "min_clearance_mm": "" if min_clearance is None else round(min_clearance, 6),
            "max_rigid_error_mm": round(max_rigid_err, 9),
            "error_count": error_count,
            "first_error": err_msg,
        })

        if idx % 10 == 0 or idx == len(files):
            print(f"  [{idx}/{len(files)}] {in_path.name}: {status} n={n_scored}/{n_max} util={utilization*100:.1f}% t={runtime_sec*1000:.1f}ms")

    # Write results.csv
    csv_fields = [
        "file", "status", "n", "raw_set_count", "n_max_ub", "n_efficiency",
        "fabric_area_mm2", "set_area_mm2", "waste_area_mm2", "utilization",
        "runtime_sec", "checker_ms", "min_clearance_mm", "max_rigid_error_mm",
        "error_count", "first_error",
    ]
    csv_path = out_dir / "results.csv"
    with open(csv_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=csv_fields)
        writer.writeheader()
        for r in rows:
            writer.writerow({k: r[k] for k in csv_fields})

    # Compute aggregate summary
    valid_rows = [r for r in rows if r["status"] == "VALID"]
    invalid_rows = [r for r in rows if r["status"] == "INVALID"]
    timeout_rows = [r for r in rows if r["status"] == "TIMEOUT"]
    crash_rows = [r for r in rows if r["status"] in ("CRASH", "NO_OUTPUT")]
    utils = [r["utilization"] for r in rows]
    runtimes = [r["runtime_sec"] for r in rows]
    runtimes_sorted = sorted(runtimes)
    p95_idx = min(len(runtimes_sorted) - 1, int(math.floor(0.95 * (len(runtimes_sorted) - 1))))

    summary = {
        "benchmark_timestamp": dt.datetime.now().isoformat(timespec="seconds"),
        "subset": subset_name,
        "solver_cmd": args.solver_cmd,
        "strategy": args.strategy,
        "time_limit_sec": args.time_limit,
        "threads": args.threads,
        "seed": args.seed,
        "checker_mode": checker_mode,
        "checker_parity_mismatches": parity_mismatches,
        "total_files": len(rows),
        "valid_count": len(valid_rows),
        "invalid_count": len(invalid_rows),
        "timeout_count": len(timeout_rows),
        "crash_count": len(crash_rows),
        "pass_rate": round(len(valid_rows) / len(rows), 6),
        "total_n": sum(r["n"] for r in rows),
        "total_n_max_ub": sum(r["n_max_ub"] for r in rows),
        "mean_n": round(statistics.fmean([r["n"] for r in rows]), 4),
        "mean_n_efficiency": round(statistics.fmean([r["n_efficiency"] for r in rows]), 6),
        "total_waste_area_mm2": round(sum(r["waste_area_mm2"] for r in rows), 3),
        "mean_waste_area_mm2": round(statistics.fmean([r["waste_area_mm2"] for r in rows]), 3),
        "mean_utilization": round(statistics.fmean(utils), 6),
        "median_utilization": round(statistics.median(utils), 6),
        "min_utilization": round(min(utils), 6),
        "max_utilization": round(max(utils), 6),
        "total_runtime_sec": round(sum(runtimes), 4),
        "mean_runtime_sec": round(statistics.fmean(runtimes), 6),
        "median_runtime_sec": round(statistics.median(runtimes), 6),
        "p95_runtime_sec": round(runtimes_sorted[p95_idx], 6),
        "max_runtime_sec": round(max(runtimes), 6),
        "mean_checker_ms": round(statistics.fmean([r["checker_ms"] for r in rows]), 3),
        "wall_clock_total_sec": round(time.perf_counter() - run_t0, 3),
    }

    summary_path = out_dir / "summary.json"
    summary_path.write_text(json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    # Export comparison charts
    util_bars = [
        (r["file"], r["utilization"] * 100.0, "#059669" if r["status"] == "VALID" else "#DC2626")
        for r in rows
    ]
    (charts_dir / "utilization_bar.svg").write_text(
        _svg_bar_chart(
            f"Benchmark Utilization — {subset_name} ({args.strategy})",
            f"Solver: {args.solver_cmd} | Valid: {summary['valid_count']}/{summary['total_files']} | Mean Util: {summary['mean_utilization']*100:.2f}%",
            util_bars,
            "Fabric Utilization (%)",
            ymax=100.0,
            suffix="%",
        ),
        encoding="utf-8",
    )

    rt_bars = [
        (r["file"], r["runtime_sec"] * 1000.0, "#2563EB" if r["status"] == "VALID" else "#DC2626")
        for r in rows
    ]
    (charts_dir / "runtime_bar.svg").write_text(
        _svg_bar_chart(
            f"Benchmark Runtime (ms) — {subset_name} ({args.strategy})",
            f"Mean: {summary['mean_runtime_sec']*1000:.2f} ms | P95: {summary['p95_runtime_sec']*1000:.2f} ms | Max: {summary['max_runtime_sec']*1000:.2f} ms",
            rt_bars,
            "Runtime (ms)",
            ymax=None,
            suffix="ms",
        ),
        encoding="utf-8",
    )

    # Export sample SVGs (best, median, worst, plus up to 2 invalid cases)
    exported_svgs: list[str] = []
    if args.export_svg_top > 0:
        sample_picks: list[dict[str, Any]] = []
        valid_with_out = [r for r in rows if r["output_path"] and r["status"] == "VALID"]
        invalid_with_out = [r for r in rows if r["output_path"] and r["status"] != "VALID"]
        if valid_with_out:
            by_u = sorted(valid_with_out, key=lambda r: r["utilization"])
            candidates = [by_u[-1], by_u[len(by_u) // 2], by_u[0]]
            if len(by_u) >= 5:
                candidates.append(by_u[-2])
                candidates.append(by_u[len(by_u) // 4])
            seen_f: set[str] = set()
            for c in candidates:
                if c["file"] not in seen_f and len(sample_picks) < args.export_svg_top:
                    seen_f.add(c["file"])
                    sample_picks.append(c)
        for inv in invalid_with_out[:2]:
            if len(sample_picks) < args.export_svg_top + 2:
                sample_picks.append(inv)

        for r in sample_picks:
            inp = json.loads(pathlib.Path(r["input_path"]).read_text(encoding="utf-8"))
            out = json.loads(pathlib.Path(r["output_path"]).read_text(encoding="utf-8"))
            svg_str = export_svg(inp, out, color_mode="set", show_grid=True, show_clearance=False)
            svg_name = f"{pathlib.Path(r['file']).stem}_{r['status'].lower()}_n{r['n']}.svg"
            (svgs_dir / svg_name).write_text(svg_str, encoding="utf-8")
            exported_svgs.append(svg_name)

    # Write Markdown report
    top5 = sorted(rows, key=lambda r: (-r["utilization"], r["runtime_sec"]))[:5]
    bot5 = sorted(rows, key=lambda r: (r["utilization"], -r["waste_area_mm2"]))[:5]
    md = [
        f"# Benchmark Report — `{subset_name}`",
        "",
        f"- **Timestamp:** `{summary['benchmark_timestamp']}`",
        f"- **Solver command:** `{summary['solver_cmd']}`",
        f"- **Config:** `strategy={summary['strategy']}`, `time_limit={summary['time_limit_sec']}s`, `threads={summary['threads']}`, `seed={summary['seed']}`, `checker={summary['checker_mode']}`",
        "",
        "## 1. Aggregate Summary",
        "",
        "| Metric | Value |",
        "|---|---:|",
        f"| Files tested | {summary['total_files']} |",
        f"| Valid / Invalid / Timeout / Crash | {summary['valid_count']} / {summary['invalid_count']} / {summary['timeout_count']} / {summary['crash_count']} ({summary['pass_rate']*100:.2f}% pass) |",
        f"| Checker Python vs C++ parity mismatches | {summary['checker_parity_mismatches']} |",
        f"| Total Sets $n$ / Theoretical $\\sum n_{{\\max}}$ | {summary['total_n']} / {summary['total_n_max_ub']} |",
        f"| Mean Utilization | {summary['mean_utilization']*100:.2f}% (median {summary['median_utilization']*100:.2f}%) |",
        f"| Total Waste Area $\\sum WA$ | {summary['total_waste_area_mm2']:,.2f} $\\text{{mm}}^2$ |",
        f"| Mean Waste Area | {summary['mean_waste_area_mm2']:,.2f} $\\text{{mm}}^2$ |",
        f"| Total Runtime | {summary['total_runtime_sec']:.3f} s (mean {summary['mean_runtime_sec']*1000:.2f} ms, P95 {summary['p95_runtime_sec']*1000:.2f} ms) |",
        f"| Mean Checker Time | {summary['mean_checker_ms']:.2f} ms |",
        "",
        "## 2. Charts",
        "",
        "![Utilization Chart](charts/utilization_bar.svg)",
        "",
        "![Runtime Chart](charts/runtime_bar.svg)",
        "",
        "## 3. Top 5 Highest Utilization Cases",
        "",
        "| File | Status | $n / n_{\\max}$ | Utilization | Waste Area ($\\text{mm}^2$) | Runtime (ms) | Min Clearance (mm) |",
        "|---|---|---:|---:|---:|---:|---:|",
    ]
    for r in top5:
        md.append(
            f"| `{r['file']}` | {r['status']} | {r['n']} / {r['n_max_ub']} | {r['utilization']*100:.2f}% | "
            f"{r['waste_area_mm2']:,.1f} | {r['runtime_sec']*1000:.2f} | {r['min_clearance_mm'] or 'N/A'} |"
        )

    md.extend([
        "",
        "## 4. Bottom 5 Lowest Utilization Cases",
        "",
        "| File | Status | $n / n_{\\max}$ | Utilization | Waste Area ($\\text{mm}^2$) | Runtime (ms) | First Error |",
        "|---|---|---:|---:|---:|---:|---|",
    ])
    for r in bot5:
        md.append(
            f"| `{r['file']}` | {r['status']} | {r['n']} / {r['n_max_ub']} | {r['utilization']*100:.2f}% | "
            f"{r['waste_area_mm2']:,.1f} | {r['runtime_sec']*1000:.2f} | {r['first_error'] or '-'} |"
        )

    if exported_svgs:
        md.extend(["", "## 5. Exported Sample Layout SVGs", ""])
        for sname in exported_svgs:
            md.append(f"- [`svg_samples/{sname}`](svg_samples/{sname})")
        md.append("")

    (out_dir / "report.md").write_text("\n".join(md), encoding="utf-8")
    print(f"\nBenchmark complete! Pass: {summary['valid_count']}/{summary['total_files']} | "
          f"Mean Util: {summary['mean_utilization']*100:.2f}% | "
          f"Total WA: {summary['total_waste_area_mm2']:,.1f} mm^2 | "
          f"Parity mismatches: {parity_mismatches}")
    print(f"Outputs written to: {out_dir}")
    return 0 if parity_mismatches == 0 else 2


if __name__ == "__main__":
    sys.exit(main())
