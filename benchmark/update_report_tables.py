#!/usr/bin/env python3
"""Auto-populate benchmark comparison tables in `docs/TECHNICAL_REPORT.md` from `summary.json` files.

Usage:
    python benchmark/update_report_tables.py \
        --report docs/TECHNICAL_REPORT.md \
        --run "Mock Baseline (rep_50)=benchmark/runs/mock_rep50/summary.json" \
        --run "Core Solver (rep_50)=benchmark/runs/core_rep50/summary.json"
"""

from __future__ import annotations

import argparse
import json
import pathlib
import sys

START_MARKER = "<!-- BENCHMARK_TABLE_START -->"
END_MARKER = "<!-- BENCHMARK_TABLE_END -->"


def build_markdown_table(entries: list[tuple[str, dict]]) -> str:
    lines = [
        "| Phiên chạy / Cấu hình | Subset | Hợp lệ | $\\sum n / \\sum n_{\\max}$ | Mean Util (%) | Median Util (%) | Tổng $WA$ ($\\text{mm}^2$) | Mean Time (ms) | P95 Time (ms) | Parity Err |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|",
    ]
    for label, s in entries:
        valid_str = f"{s['valid_count']}/{s['total_files']} ({s['pass_rate']*100:.1f}%)"
        n_str = f"{s['total_n']} / {s['total_n_max_ub']}"
        lines.append(
            f"| {label} | `{s['subset']}` | {valid_str} | {n_str} | "
            f"{s['mean_utilization']*100:.2f}% | {s['median_utilization']*100:.2f}% | "
            f"{s['total_waste_area_mm2']:,.1f} | {s['mean_runtime_sec']*1000:.2f} | "
            f"{s['p95_runtime_sec']*1000:.2f} | {s['checker_parity_mismatches']} |"
        )
    return "\n".join(lines)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description="Update TECHNICAL_REPORT.md benchmark table from summary.json runs.")
    parser.add_argument("--report", default="docs/TECHNICAL_REPORT.md", help="Target Markdown report file.")
    parser.add_argument(
        "--run",
        action="append",
        required=True,
        help='Entry formatted as "Label=path/to/summary.json" (repeatable).',
    )
    args = parser.parse_args(argv)

    entries: list[tuple[str, dict]] = []
    for spec in args.run:
        if "=" not in spec:
            raise ValueError(f"Expected 'Label=path/to/summary.json', got: {spec}")
        label, path_str = spec.split("=", 1)
        data = json.loads(pathlib.Path(path_str).read_text(encoding="utf-8"))
        entries.append((label.strip(), data))

    report_path = pathlib.Path(args.report)
    text = report_path.read_text(encoding="utf-8")
    if START_MARKER not in text or END_MARKER not in text:
        raise ValueError(f"Report {report_path} missing {START_MARKER} / {END_MARKER} markers.")

    before, rest = text.split(START_MARKER, 1)
    _, after = rest.split(END_MARKER, 1)
    table_md = build_markdown_table(entries)
    updated = f"{before}{START_MARKER}\n{table_md}\n{END_MARKER}{after}"
    report_path.write_text(updated, encoding="utf-8")
    print(f"Updated benchmark table in {report_path} with {len(entries)} run(s).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
