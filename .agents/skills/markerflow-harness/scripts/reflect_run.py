#!/usr/bin/env python3
"""
Contrastive evaluator for Harness²-style recursive optimization on MarkerFlow.

Compares a baseline and candidate benchmark summary JSON, enforces the strict
0-violation / 0-timeout competition gate, prints contrastive deltas, and
optionally appends an evidence-backed entry to references/experience_log.md.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
from pathlib import Path
from typing import Any


def load_summary(path: Path) -> dict[str, Any]:
    with path.open("r", encoding="utf-8") as f:
        data = json.load(f)
    if not isinstance(data, dict):
        raise ValueError(f"Expected JSON object in {path}")
    return data


def get_num(d: dict[str, Any], *keys: str, default: float = 0.0) -> float:
    for k in keys:
        if k in d and d[k] is not None:
            return float(d[k])
    return default


def get_int(d: dict[str, Any], *keys: str, default: int = 0) -> int:
    for k in keys:
        if k in d and d[k] is not None:
            return int(d[k])
    return default


def evaluate(base: dict[str, Any], cand: dict[str, Any]) -> dict[str, Any]:
    cand_invalid = get_int(cand, "invalid_count", "invalid", "failed_count", default=0)
    cand_timeouts = get_int(cand, "timeout_count", "timeouts", default=0)
    base_invalid = get_int(base, "invalid_count", "invalid", "failed_count", default=0)

    base_wa = get_num(base, "total_waste_area_mm2", "total_waste_area", "mean_waste_area_mm2", "avg_waste_area", "waste_area")
    cand_wa = get_num(cand, "total_waste_area_mm2", "total_waste_area", "mean_waste_area_mm2", "avg_waste_area", "waste_area")

    base_util = get_num(base, "mean_utilization", "avg_utilization", "utilization")
    cand_util = get_num(cand, "mean_utilization", "avg_utilization", "utilization")
    # Normalize 0..1 to percentage if needed
    if 0.0 < base_util <= 1.0 and 0.0 < cand_util <= 1.0:
        base_util *= 100.0
        cand_util *= 100.0

    base_n = get_num(base, "total_n", "avg_n", "mean_n", "n")
    cand_n = get_num(cand, "total_n", "avg_n", "mean_n", "n")

    base_rt = get_num(base, "mean_runtime_sec", "avg_runtime_s", "mean_runtime_s", "total_runtime_sec", "total_runtime_s", "runtime_s")
    cand_rt = get_num(cand, "mean_runtime_sec", "avg_runtime_s", "mean_runtime_s", "total_runtime_sec", "total_runtime_s", "runtime_s")

    delta_wa = cand_wa - base_wa
    delta_util = cand_util - base_util
    delta_n = cand_n - base_n
    delta_rt = cand_rt - base_rt

    if cand_invalid > 0 or cand_timeouts > 0:
        verdict = "REJECT"
        reason = f"Hard gate failed: invalid={cand_invalid}, timeouts={cand_timeouts}"
    elif base_invalid > 0 and cand_invalid == 0:
        verdict = "KEEP"
        reason = f"Eliminated all invalid runs ({base_invalid} -> 0)"
    elif base_wa > 0 and delta_wa <= -0.01:
        verdict = "KEEP"
        reason = f"Lower Waste Area by {-delta_wa:.2f} mm^2 (delta_n={delta_n:+.3f}, delta_util={delta_util:+.3f}%)"
    elif base_wa == 0 and delta_util > 0.01:
        verdict = "KEEP"
        reason = f"Higher utilization by {delta_util:+.3f}% (delta_n={delta_n:+.3f})"
    elif abs(delta_wa) < 0.01 and delta_rt < -0.05:
        verdict = "KEEP"
        reason = f"Tied WA (<0.01 mm^2) with faster runtime ({delta_rt:+.3f}s)"
    else:
        verdict = "REJECT"
        reason = f"No net improvement (delta_wa={delta_wa:+.2f}, delta_util={delta_util:+.3f}%, delta_rt={delta_rt:+.3f}s)"

    return {
        "verdict": verdict,
        "reason": reason,
        "baseline": {
            "invalid": base_invalid,
            "n": base_n,
            "utilization_pct": base_util,
            "waste_area": base_wa,
            "runtime_s": base_rt,
        },
        "candidate": {
            "invalid": cand_invalid,
            "timeouts": cand_timeouts,
            "n": cand_n,
            "utilization_pct": cand_util,
            "waste_area": cand_wa,
            "runtime_s": cand_rt,
        },
        "delta": {
            "n": delta_n,
            "utilization_pct": delta_util,
            "waste_area": delta_wa,
            "runtime_s": delta_rt,
        },
    }


def append_experience(log_path: Path, label: str, hypothesis: str, result: dict[str, Any]) -> None:
    today = dt.date.today().isoformat()
    d = result["delta"]
    c = result["candidate"]
    b = result["baseline"]
    entry = (
        f"\n## Experiment — {label} [{result['verdict']}]\n"
        f"- **Date:** {today}\n"
        f"- **Hypothesis:** {hypothesis or '(not specified)'}\n"
        f"- **Evidence:**\n"
        f"  - Verdict: **{result['verdict']}** — {result['reason']}\n"
        f"  - Utilization: `{b['utilization_pct']:.2f}%` -> `{c['utilization_pct']:.2f}%` (`{d['utilization_pct']:+.2f}%`)\n"
        f"  - Sets (`n`): `{b['n']:.3f}` -> `{c['n']:.3f}` (`{d['n']:+.3f}`)\n"
        f"  - Waste Area: `{b['waste_area']:.2f}` -> `{c['waste_area']:.2f}` (`{d['waste_area']:+.2f}`)\n"
        f"  - Runtime: `{b['runtime_s']:.3f}s` -> `{c['runtime_s']:.3f}s` (`{d['runtime_s']:+.3f}s`)\n"
        f"  - Safety Gate: `invalid={c['invalid']}`, `timeouts={c['timeouts']}`\n"
        f"- **Takeaway:** _Fill in root cause & next action after reviewing per-file diffs._\n"
    )
    with log_path.open("a", encoding="utf-8") as f:
        f.write(entry)


def main() -> int:
    parser = argparse.ArgumentParser(description="Harness² contrastive benchmark evaluator for MarkerFlow")
    parser.add_argument("--baseline", required=True, type=Path, help="Baseline summary JSON")
    parser.add_argument("--candidate", required=True, type=Path, help="Candidate summary JSON")
    parser.add_argument("--label", default="unnamed_experiment", help="Experiment name")
    parser.add_argument("--hypothesis", default="", help="What was changed and why")
    parser.add_argument("--append-log", action="store_true", help="Append result to experience_log.md")
    parser.add_argument("--json", action="store_true", help="Print structured JSON output")
    args = parser.parse_args()

    res = evaluate(load_summary(args.baseline), load_summary(args.candidate))

    if args.append_log:
        log_path = Path(__file__).resolve().parent.parent / "references" / "experience_log.md"
        append_experience(log_path, args.label, args.hypothesis, res)

    if args.json:
        print(json.dumps(res, indent=2))
    else:
        print(f"=== MarkerFlow Harness Reflection: {args.label} ===")
        print(f"Verdict : {res['verdict']}")
        print(f"Reason  : {res['reason']}")
        d = res["delta"]
        print(f"Deltas  : n={d['n']:+.3f} | util={d['utilization_pct']:+.3f}% | WA={d['waste_area']:+.2f} | rt={d['runtime_s']:+.3f}s")

    return 0 if res["verdict"] == "KEEP" else 1


if __name__ == "__main__":
    sys.exit(main())
