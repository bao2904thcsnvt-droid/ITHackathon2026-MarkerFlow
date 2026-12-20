"""
Zero-Friction Adapter Pattern for MarkerFlow Studio.
Automatically discovers and integrates:
  1. Native C++20 Solver binary (Quân) via exact CLI contract + progress.jsonl streaming
  2. Native Exact Checker & SVG Exporter (Thiên) via Python import from repo root `checker/`
Falls back seamlessly to built-in Python equivalents when running standalone before merge.
"""

from __future__ import annotations

import inspect
import json
import os
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Tuple

from .fallback_checker import check_solution as fallback_check_solution
from .fallback_checker import compute_tightest_gap
from .fallback_svg import export_svg as fallback_export_svg

WEB_DIR = Path(__file__).resolve().parents[1]
REPO_ROOT = Path(__file__).resolve().parents[2]


def ensure_repo_root_on_sys_path() -> Path:
    """Guarantee repo root (parent of web/) is on sys.path regardless of CWD."""
    root_str = str(REPO_ROOT)
    if root_str not in sys.path:
        sys.path.insert(0, root_str)
    return REPO_ROOT


ensure_repo_root_on_sys_path()


@dataclass(frozen=True)
class EngineInfo:
    solver_engine: str        # "C++20 Native" | "Fallback Demo"
    solver_is_native: bool
    solver_path: Optional[str]
    checker_engine: str       # "Exact Checker (Native)" | "Exact Checker (Fallback)"
    checker_is_native: bool
    svg_engine: str           # "SVG Exporter (Native)" | "SVG Exporter (Fallback)"
    svg_is_native: bool
    cpu_count: int


def find_solver_binary() -> Optional[Path]:
    """Auto-detect Quân's native C++20 solver binary."""
    env_bin = os.environ.get("SOLVER_BIN", "").strip()
    candidates: list[Path] = []
    if env_bin:
        candidates.append(Path(env_bin))

    if os.name == "nt":
        candidates.extend([
            REPO_ROOT / "build" / "solver.exe",
            REPO_ROOT / "build" / "Release" / "solver.exe",
            REPO_ROOT / "build" / "RelWithDebInfo" / "solver.exe",
            REPO_ROOT / "build" / "solver",
        ])
    else:
        candidates.extend([
            REPO_ROOT / "build" / "solver",
            REPO_ROOT / "build" / "Release" / "solver",
            REPO_ROOT / "build" / "solver.exe",
        ])

    for cand in candidates:
        try:
            if cand.is_file():
                if os.name == "nt" or os.access(cand, os.X_OK):
                    return cand.resolve()
        except OSError:
            continue
    return None


def find_checker_binary() -> Optional[Path]:
    """C++20 exact checker (`checker_bin`), built next to the solver (see Dockerfile.vercel)."""
    env_bin = os.environ.get("CHECKER_BIN", "").strip()
    names = ["checker_bin.exe", "checker_bin"] if os.name == "nt" else ["checker_bin", "checker_bin.exe"]
    candidates = ([Path(env_bin)] if env_bin else []) + [REPO_ROOT / "build" / n for n in names]
    for cand in candidates:
        try:
            if cand.is_file() and (os.name == "nt" or os.access(cand, os.X_OK)):
                return cand.resolve()
        except OSError:
            continue
    return None


# Above this many placements the Python checker and the O(n log n) tightest-gap search dominate the
# job time (128k circles: ~7 s after a 2.8 s solve on the 1-CPU Vercel container).
LARGE_LAYOUT_PLACEMENTS = 5000


def _run_cpp_checker(
    checker_bin: Path,
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
    rotation_mode: str,
) -> Dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="mf_check_") as tmp:
        in_path = Path(tmp) / "input.json"
        out_path = Path(tmp) / "output.json"
        in_path.write_text(json.dumps(input_data, separators=(",", ":")), encoding="utf-8")
        out_path.write_text(json.dumps(output_data, separators=(",", ":")), encoding="utf-8")
        proc = subprocess.run(
            [str(checker_bin), "--input", str(in_path), "--output", str(out_path),
             "--rotation-mode", "ortho90" if rotation_mode == "ortho90" else "free", "--json"],
            capture_output=True, text=True, timeout=120,
        )
    if proc.returncode not in (0, 1):  # 0 = VALID, 1 = INVALID; anything else is a checker failure
        raise RuntimeError(f"checker_bin exited with {proc.returncode}: {proc.stderr[:200]}")
    return json.loads(proc.stdout)


def _load_native_checker() -> Optional[Callable[..., Dict[str, Any]]]:
    ensure_repo_root_on_sys_path()
    try:
        from checker.exact_checker import check_solution as native_check  # type: ignore
        if callable(native_check):
            return native_check
    except Exception:
        return None
    return None


def _load_native_svg_exporter() -> Optional[Callable[..., Any]]:
    ensure_repo_root_on_sys_path()
    try:
        from checker.svg_export import export_svg as native_svg  # type: ignore
        if callable(native_svg):
            return native_svg
    except Exception:
        return None
    return None


def read_output_json_safe(
    output_path: Path,
    retries: int = 5,
    retry_delay_s: float = 0.02,
) -> Optional[Dict[str, Any]]:
    """
    Windows-safe concurrent reader for solver <out.json>.
    Retries lightly on PermissionError / OSError / JSONDecodeError during atomic file replace.
    """
    if not output_path.is_file():
        return None
    for attempt in range(max(1, retries)):
        try:
            text = output_path.read_text(encoding="utf-8")
            if not text.strip():
                if attempt + 1 < retries:
                    time.sleep(retry_delay_s)
                    continue
                return None
            data = json.loads(text)
            if isinstance(data, dict) and isinstance(data.get("placements"), list):
                return data
            return None
        except (PermissionError, OSError, json.JSONDecodeError):
            if attempt + 1 < retries:
                time.sleep(retry_delay_s)
                continue
            return None
    return None


def read_progress_jsonl_safe(
    progress_path: Path,
    offset: int,
    retries: int = 4,
    retry_delay_s: float = 0.02,
    allow_partial_eof: bool = False,
) -> Tuple[List[Dict[str, Any]], int]:
    """
    Windows-safe concurrent tailer for solver <progress.jsonl>.
    Only advances byte offset past complete newline-terminated JSON records (unless allow_partial_eof=True),
    and retries briefly on PermissionError / OSError / transient JSONDecodeError.
    """
    if not progress_path.is_file():
        return ([], offset)

    for attempt in range(max(1, retries)):
        try:
            with open(progress_path, "rb") as f:
                f.seek(offset)
                chunk = f.read()
        except (PermissionError, OSError):
            if attempt + 1 < retries:
                time.sleep(retry_delay_s)
                continue
            return ([], offset)

        if not chunk:
            return ([], offset)

        records: List[Dict[str, Any]] = []
        consumed = 0
        lines = chunk.splitlines(keepends=True)
        parse_retry = False

        for raw_line in lines:
            has_newline = raw_line.endswith(b"\n")
            if not has_newline and not allow_partial_eof:
                # Solver is still writing this line; stop here and retry on next poll
                break
            stripped = raw_line.strip()
            if not stripped:
                consumed += len(raw_line)
                continue
            try:
                rec = json.loads(stripped.decode("utf-8"))
                if isinstance(rec, dict):
                    records.append(rec)
                consumed += len(raw_line)
            except (UnicodeDecodeError, json.JSONDecodeError):
                if attempt + 1 < retries:
                    parse_retry = True
                    break
                # Skip permanently malformed line after exhausting retries
                consumed += len(raw_line)

        if parse_retry:
            time.sleep(retry_delay_s)
            continue

        return (records, offset + consumed)

    return ([], offset)


def get_engine_info() -> EngineInfo:
    solver_bin = find_solver_binary()
    native_checker = _load_native_checker()
    native_svg = _load_native_svg_exporter()
    return EngineInfo(
        solver_engine="C++20 Native" if solver_bin is not None else "Fallback Demo",
        solver_is_native=solver_bin is not None,
        solver_path=str(solver_bin) if solver_bin is not None else None,
        checker_engine="Exact Checker (Native)" if native_checker is not None else "Exact Checker (Fallback)",
        checker_is_native=native_checker is not None,
        svg_engine="SVG Exporter (Native)" if native_svg is not None else "SVG Exporter (Fallback)",
        svg_is_native=native_svg is not None,
        cpu_count=os.cpu_count() or 4,
    )


def build_solver_command(
    input_path: Path,
    output_path: Path,
    progress_jsonl: Path,
    time_limit: float,
    threads: int,
    seed: int,
    strategy: str,
    rotation_mode: str = "free",
) -> tuple[list[str], str, bool]:
    """
    Build exact CLI command for either Native C++20 solver or Fallback Python Demo solver.
    Both follow the identical CLI contract:
      solver --input <in.json> --output <out.json> --time-limit <sec>
             --threads <N> --seed <S> --strategy <auto|fast|block|gls>
             --rotation-mode <free|ortho90> --progress-jsonl <progress.jsonl>
    """
    solver_bin = find_solver_binary()
    rot_mode = "ortho90" if rotation_mode == "ortho90" else "free"
    common_args = [
        "--input", str(input_path),
        "--output", str(output_path),
        "--time-limit", str(float(time_limit)),
        "--threads", str(max(1, int(threads))),
        "--seed", str(int(seed)),
        "--strategy", str(strategy),
        "--rotation-mode", rot_mode,
        "--progress-jsonl", str(progress_jsonl),
    ]
    if solver_bin is not None:
        return ([str(solver_bin), *common_args], "C++20 Native", True)

    fallback_script = Path(__file__).resolve().parent / "fallback_solver.py"
    return ([sys.executable, str(fallback_script), *common_args], "Fallback Demo", False)


def launch_solver_subprocess(
    input_path: Path,
    output_path: Path,
    progress_jsonl: Path,
    time_limit: float,
    threads: int,
    seed: int,
    strategy: str,
    rotation_mode: str = "free",
) -> tuple[subprocess.Popen[bytes], str, bool]:
    cmd, engine_name, is_native = build_solver_command(
        input_path=input_path,
        output_path=output_path,
        progress_jsonl=progress_jsonl,
        time_limit=time_limit,
        threads=threads,
        seed=seed,
        strategy=strategy,
        rotation_mode=rotation_mode,
    )
    creationflags = 0
    if os.name == "nt":
        creationflags = getattr(subprocess, "CREATE_NO_WINDOW", 0)
    proc = subprocess.Popen(
        cmd,
        cwd=str(REPO_ROOT),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        creationflags=creationflags,
    )
    return (proc, engine_name, is_native)


def run_check_solution(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
    rotation_mode: str = "free",
) -> Dict[str, Any]:
    """
    Run Exact Checker (Thiên's native checker if present, else built-in exact fallback).
    Guarantees consistent schema and always attaches tightest_gap for UI caliper inspection.
    """
    placements = output_data.get("placements") if isinstance(output_data, dict) else None
    is_large = isinstance(placements, list) and len(placements) > LARGE_LAYOUT_PLACEMENTS
    checker_bin = find_checker_binary() if is_large else None
    result: Optional[Dict[str, Any]] = None
    if checker_bin is not None:
        # Same rules and JSON schema as checker/exact_checker.py (tests/test_checker.py parity), ~5x faster
        try:
            result = _run_cpp_checker(checker_bin, input_data, output_data, rotation_mode)
        except Exception:
            result = None  # fall back to the Python checker below
    if result is None:
        native_check = _load_native_checker()
        if native_check is not None:
            try:
                sig = inspect.signature(native_check)
                if "rotation_mode" in sig.parameters:
                    raw = native_check(input_data, output_data, rotation_mode=rotation_mode)
                else:
                    raw = native_check(input_data, output_data)
                result = dict(raw)
            except Exception:
                result = fallback_check_solution(input_data, output_data)
        else:
            result = fallback_check_solution(input_data, output_data)

    # Ensure tightest_gap metadata exists for Zoom-to-Tightest-Gap CAD inspection.
    # shortcut: skipped above LARGE_LAYOUT_PLACEMENTS (min_clearance_mm is still exact); the UI
    # disables "Tightest Gap" then. Upgrade: return the closest pair from checker_bin.
    if is_large:
        result["tightest_gap"] = None
        result["tightest_gap_skipped"] = True
    elif "tightest_gap" not in result or result["tightest_gap"] is None:
        try:
            result["tightest_gap"] = compute_tightest_gap(input_data, output_data)
        except Exception:
            result["tightest_gap"] = None

    # BUG-11: same sign convention as min_clearance_mm (overlap clamps to 0.0); the depth of an
    # overlap is reported separately as penetration_mm.
    gap = result.get("tightest_gap")
    if isinstance(gap, dict) and isinstance(gap.get("distance_mm"), (int, float)) and gap["distance_mm"] < 0:
        gap["penetration_mm"] = round(-float(gap["distance_mm"]), 6)
        gap["distance_mm"] = 0.0

    return result


def run_export_svg(
    input_data: Dict[str, Any],
    output_data: Dict[str, Any],
    check_result: Optional[Dict[str, Any]] = None,
) -> str:
    """
    Generate high-precision SVG (Thiên's native exporter if present, else built-in CAD SVG).
    Adapts cleanly to both string-returning and path-writing native signatures.
    """
    native_svg = _load_native_svg_exporter()
    if native_svg is not None:
        try:
            sig = inspect.signature(native_svg)
            params = list(sig.parameters.values())
            if len(params) >= 3 and "out" in params[2].name.lower():
                with tempfile.NamedTemporaryFile(suffix=".svg", delete=False) as tf:
                    tmp_path = Path(tf.name)
                try:
                    native_svg(input_data, output_data, str(tmp_path))
                    if tmp_path.exists() and tmp_path.stat().st_size > 0:
                        return tmp_path.read_text(encoding="utf-8")
                finally:
                    tmp_path.unlink(missing_ok=True)
            else:
                third_name = params[2].name.lower() if len(params) >= 3 else ""
                if len(params) >= 3 and ("check" in third_name or "result" in third_name):
                    res = native_svg(input_data, output_data, check_result)
                elif len(params) >= 3 and "color" in third_name:
                    res = native_svg(input_data, output_data, color_mode="set")
                else:
                    res = native_svg(input_data, output_data)
                if isinstance(res, str) and "<svg" in res:
                    return res
        except Exception:
            pass

    return fallback_export_svg(input_data, output_data, check_result)
