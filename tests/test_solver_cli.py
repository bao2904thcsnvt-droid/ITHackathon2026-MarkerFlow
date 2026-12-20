"""Solver CLI must reject bad numeric options with exit code 2 instead of crashing (BUG-09)."""

import json
import pathlib
import subprocess

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOLVER = next((p for p in (ROOT / "build" / "solver.exe", ROOT / "build" / "solver") if p.exists()), None)

pytestmark = pytest.mark.skipif(SOLVER is None, reason="build/solver not built")


@pytest.mark.parametrize("bad", [
    ["--time-limit", "abc"], ["--time-limit", "3abc"], ["--time-limit", "0"], ["--time-limit", "nan"],
    ["--threads", "abc"], ["--threads", "4x"], ["--threads", "-2"],
    ["--seed", "abc"], ["--seed", "7z"], ["--seed", "-1"],
])
def test_bad_numeric_option_exits_2(tmp_path, bad):
    inp = tmp_path / "in.json"
    inp.write_text(json.dumps({"L": 101, "W": 50, "pieces": [
        {"id": "S", "quantity": 1, "vertices": [[0, 0], [50, 0], [50, 50], [0, 50]]}]}), encoding="utf-8")
    proc = subprocess.run([str(SOLVER), "--input", str(inp), "--output", str(tmp_path / "out.json"), *bad],
                          capture_output=True, text=True, timeout=30)
    assert proc.returncode == 2, (bad, proc.returncode, proc.stderr)
