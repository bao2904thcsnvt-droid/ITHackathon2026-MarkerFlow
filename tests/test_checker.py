"""Comprehensive pytest test suite for Exact Vector Checker (Python & C++20) and SVG Exporter."""

from __future__ import annotations

import json
import math
import pathlib
import subprocess
import sys
import xml.etree.ElementTree as ET
from typing import Any

import pytest

REPO_ROOT = pathlib.Path(__file__).resolve().parent.parent
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from checker.exact_checker import EPS, KERF_GAP, check_solution
from checker.svg_export import export_svg
from tests.mock_solver import solve_mock

CPP_BIN = REPO_ROOT / "build" / ("checker_bin.exe" if sys.platform.startswith("win") else "checker_bin")
SYNTHETIC_DIR = REPO_ROOT / "tests" / "synthetic"


def _rot_trans(
    verts: list[list[float]],
    angle_deg: float,
    dx: float,
    dy: float,
    pivot: tuple[float, float] = (0.0, 0.0),
) -> list[list[float]]:
    rad = math.radians(angle_deg)
    c = math.cos(rad)
    s = math.sin(rad)
    px, py = pivot
    out = []
    for x, y in verts:
        rx = c * (x - px) - s * (y - py) + px + dx
        ry = s * (x - px) + c * (y - py) + py + dy
        out.append([rx, ry])
    return out


def _run_cpp_checker(
    tmp_path: pathlib.Path,
    inp: dict[str, Any],
    out: dict[str, Any],
    rotation_mode: str = "free",
) -> dict[str, Any]:
    in_file = tmp_path / "in.json"
    out_file = tmp_path / "out.json"
    in_file.write_text(json.dumps(inp), encoding="utf-8")
    out_file.write_text(json.dumps(out), encoding="utf-8")
    proc = subprocess.run(
        [
            str(CPP_BIN),
            "--input", str(in_file),
            "--output", str(out_file),
            "--rotation-mode", rotation_mode,
            "--json",
        ],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode in (0, 1), f"C++ checker crashed ({proc.returncode}): {proc.stderr}"
    res = json.loads(proc.stdout)
    assert (proc.returncode == 0) == res["valid"]
    return res


def _assert_parity(
    tmp_path: pathlib.Path,
    inp: dict[str, Any],
    out: dict[str, Any],
    rotation_mode: str = "free",
) -> dict[str, Any]:
    """Run Python and C++20 checkers and verify 100% agreement on every schema field."""
    py_res = check_solution(inp, out, rotation_mode=rotation_mode)
    if not CPP_BIN.exists():
        pytest.fail(f"Expected built C++20 checker binary at {CPP_BIN}")
    cpp_res = _run_cpp_checker(tmp_path, inp, out, rotation_mode=rotation_mode)

    required_keys = {
        "valid",
        "n",
        "raw_set_count",
        "invalid_set_ids",
        "fabric_area",
        "set_area",
        "waste_area",
        "utilization",
        "min_clearance_mm",
        "max_rigid_error_mm",
        "errors",
    }
    assert set(py_res.keys()) == required_keys
    assert set(cpp_res.keys()) == required_keys

    assert py_res["valid"] == cpp_res["valid"]
    assert py_res["n"] == cpp_res["n"]
    assert py_res["raw_set_count"] == cpp_res["raw_set_count"]
    assert py_res["invalid_set_ids"] == cpp_res["invalid_set_ids"]
    assert py_res["fabric_area"] == pytest.approx(cpp_res["fabric_area"], abs=1e-9)
    assert py_res["set_area"] == pytest.approx(cpp_res["set_area"], abs=1e-9)
    assert py_res["waste_area"] == pytest.approx(cpp_res["waste_area"], abs=1e-6)
    assert py_res["utilization"] == pytest.approx(cpp_res["utilization"], abs=1e-9)
    assert py_res["max_rigid_error_mm"] == pytest.approx(cpp_res["max_rigid_error_mm"], abs=1e-9)

    if py_res["min_clearance_mm"] is None:
        assert cpp_res["min_clearance_mm"] is None
    else:
        assert cpp_res["min_clearance_mm"] is not None
        assert py_res["min_clearance_mm"] == pytest.approx(cpp_res["min_clearance_mm"], abs=1e-7)

    assert len(py_res["errors"]) == len(cpp_res["errors"])
    for pe, ce in zip(py_res["errors"], cpp_res["errors"]):
        assert pe["code"] == ce["code"]
        assert pe["set_ids"] == ce["set_ids"]
        assert pe["piece_indices"] == ce["piece_indices"]
        if pe["location"] is None:
            assert ce["location"] is None
        else:
            assert ce["location"] is not None
            assert pe["location"][0] == pytest.approx(ce["location"][0], abs=1e-5)
            assert pe["location"][1] == pytest.approx(ce["location"][1], abs=1e-5)

    return py_res


@pytest.fixture
def btc_example_input() -> dict[str, Any]:
    return {
        "L": 6000,
        "W": 1500,
        "pieces": [
            {"id": "R1", "quantity": 2, "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"id": "C1", "quantity": 1, "radius": 50},
        ],
    }


@pytest.fixture
def btc_example_valid_2sets() -> dict[str, Any]:
    return {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"set_id": 1, "piece_id": "R1", "vertices": [[180, 0], [180, 60], [100, 60], [100, 0]]},
            {"set_id": 1, "piece_id": "C1", "center": [260, 50]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[400, 0], [460, 0], [460, 80], [400, 80]]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[580, 0], [580, 60], [500, 60], [500, 0]]},
            {"set_id": 2, "piece_id": "C1", "center": [660, 50]},
        ]
    }


# ---------------------------------------------------------------------------
# 1. Valid cases & BTC live-verified reference cases
# ---------------------------------------------------------------------------

def test_btc_case_a_valid_2_sets(tmp_path: pathlib.Path, btc_example_input: dict, btc_example_valid_2sets: dict) -> None:
    res = _assert_parity(tmp_path, btc_example_input, btc_example_valid_2sets)
    assert res["valid"] is True
    assert res["n"] == 2
    assert res["raw_set_count"] == 2
    assert res["invalid_set_ids"] == []
    expected_set_area = 2 * 4800.0 + math.pi * 50.0 * 50.0
    assert res["set_area"] == pytest.approx(expected_set_area, abs=1e-9)
    assert res["waste_area"] == pytest.approx(9_000_000.0 - 2 * expected_set_area, abs=1e-6)
    # Closest pair in Case A: R1#1 at x=180 to C1#1 at center (260, 50) r=50 -> left edge x=210 -> gap=30.0
    assert res["min_clearance_mm"] == pytest.approx(30.0, abs=1e-6)
    assert res["max_rigid_error_mm"] <= 1e-12
    assert res["errors"] == []


def test_btc_case_b_empty_placements_valid(tmp_path: pathlib.Path, btc_example_input: dict) -> None:
    res = _assert_parity(tmp_path, btc_example_input, {"placements": []})
    assert res["valid"] is True
    assert res["n"] == 0
    assert res["raw_set_count"] == 0
    assert res["waste_area"] == pytest.approx(9_000_000.0)
    assert res["utilization"] == 0.0
    assert res["min_clearance_mm"] is None
    assert res["errors"] == []


def test_arbitrary_continuous_rotation_valid(tmp_path: pathlib.Path) -> None:
    tri = [[0.0, 0.0], [120.0, 0.0], [35.0, 95.0]]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "T", "quantity": 1, "vertices": tri}]}
    placed = _rot_trans(tri, 37.4281, 300.0, 400.0)
    out = {"placements": [{"set_id": 1, "piece_id": "T", "vertices": placed}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is True
    assert res["n"] == 1
    assert res["max_rigid_error_mm"] < 1e-12


# ---------------------------------------------------------------------------
# 2. Rigid transform checks (mirror, scale, vertex order, rounding)
# ---------------------------------------------------------------------------

def test_mirror_flip_must_fail(tmp_path: pathlib.Path) -> None:
    # Asymmetric L-shape mirrored across X -> MUST FAIL
    L_poly = [[0, 0], [100, 0], [100, 30], [30, 30], [30, 120], [0, 120]]
    mirrored = [[100 - x, y] for x, y in L_poly]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "L", "quantity": 1, "vertices": L_poly}]}
    out = {"placements": [{"set_id": 1, "piece_id": "L", "vertices": mirrored}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert res["n"] == 0
    assert res["invalid_set_ids"] == [1]
    assert any(e["code"] == "RIGID_TRANSFORM_VIOLATION" for e in res["errors"])


def test_slight_scale_1_0001x_must_fail(tmp_path: pathlib.Path) -> None:
    sq = [[0.0, 0.0], [100.0, 0.0], [100.0, 100.0], [0.0, 100.0]]
    scaled = [[x * 1.0001 + 10.0, y * 1.0001 + 10.0] for x, y in sq]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "S", "quantity": 1, "vertices": sq}]}
    out = {"placements": [{"set_id": 1, "piece_id": "S", "vertices": scaled}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert res["n"] == 0
    assert any(e["code"] == "RIGID_TRANSFORM_VIOLATION" for e in res["errors"])


def test_wrong_vertex_order_must_fail(tmp_path: pathlib.Path) -> None:
    rect = [[0.0, 0.0], [80.0, 0.0], [80.0, 40.0], [0.0, 40.0]]
    # Cyclic shift by 1 vertex changes vertex correspondence (80x40 vs 40x80 correspondence!)
    shifted = rect[1:] + rect[:1]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "R", "quantity": 1, "vertices": rect}]}
    out = {"placements": [{"set_id": 1, "piece_id": "R", "vertices": shifted}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert any(e["code"] == "RIGID_TRANSFORM_VIOLATION" for e in res["errors"])


def test_missing_one_vertex_must_fail(tmp_path: pathlib.Path, btc_example_input: dict) -> None:
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "vertices": [[0, 0], [60, 0], [60, 80]]},  # missing 4th vertex
            {"set_id": 1, "piece_id": "R1", "vertices": [[180, 0], [180, 60], [100, 60], [100, 0]]},
            {"set_id": 1, "piece_id": "C1", "center": [260, 50]},
        ]
    }
    res = _assert_parity(tmp_path, btc_example_input, out)
    assert res["valid"] is False
    assert res["n"] == 0
    assert any(e["code"] == "VERTEX_COUNT_MISMATCH" for e in res["errors"])


def test_tiny_rounding_within_eps_passes(tmp_path: pathlib.Path) -> None:
    rect = [[0.0, 0.0], [100.0, 0.0], [100.0, 50.0], [0.0, 50.0]]
    perturbed = [[10.0 + 3e-7, 10.0], [110.0 - 2e-7, 10.0], [110.0, 60.0 + 3e-7], [10.0, 60.0 - 2e-7]]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "R", "quantity": 1, "vertices": rect}]}
    out = {"placements": [{"set_id": 1, "piece_id": "R", "vertices": perturbed}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is True
    assert res["max_rigid_error_mm"] <= EPS


# ---------------------------------------------------------------------------
# 3. Kerf clearance boundary tolerance (0.999998 FAIL vs 0.9999995 & 1.0 PASS)
# ---------------------------------------------------------------------------

@pytest.mark.parametrize(
    "gap,expected_valid",
    [
        (0.999998, False),   # 1 - 2e-6 -> FAIL (verified on BTC web checker Case H2)
        (0.9999995, True),   # 1 - 5e-7 -> PASS (verified on BTC web checker Case H1)
        (1.000000, True),    # exact 1.0 -> PASS
        (1.000001, True),    # strictly > 1.0 -> PASS
        (0.0, False),        # touching -> FAIL
    ],
)
def test_clearance_exact_boundary(tmp_path: pathlib.Path, gap: float, expected_valid: bool) -> None:
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "R", "quantity": 2, "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]}]}
    x2 = 60.0 + gap
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "R", "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"set_id": 1, "piece_id": "R", "vertices": [[x2, 0], [x2 + 60, 0], [x2 + 60, 80], [x2, 80]]},
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is expected_valid
    assert res["n"] == (1 if expected_valid else 0)
    assert res["min_clearance_mm"] == pytest.approx(gap, abs=1e-7)
    if not expected_valid:
        assert any(e["code"] == "CLEARANCE_VIOLATION" for e in res["errors"])


# ---------------------------------------------------------------------------
# 4. Concave nesting (valid in notch vs invalid inside interior)
# ---------------------------------------------------------------------------

def test_concave_L_notch_valid_and_invalid(tmp_path: pathlib.Path) -> None:
    L_poly = [[0, 0], [200, 0], [200, 40], [40, 40], [40, 200], [0, 200]]
    small = [[0, 0], [100, 0], [100, 100], [0, 100]]
    inp = {
        "L": 1000,
        "W": 1000,
        "pieces": [
            {"id": "L", "quantity": 1, "vertices": L_poly},
            {"id": "B", "quantity": 1, "vertices": small},
        ],
    }

    # Nested cleanly inside notch with 1.001 mm gap from both arms (x>=41.001, y>=41.001)
    out_pass = {
        "placements": [
            {"set_id": 1, "piece_id": "L", "vertices": L_poly},
            {"set_id": 1, "piece_id": "B", "vertices": [[41.001, 41.001], [141.001, 41.001], [141.001, 141.001], [41.001, 141.001]]},
        ]
    }
    res_pass = _assert_parity(tmp_path, inp, out_pass)
    assert res_pass["valid"] is True
    assert res_pass["min_clearance_mm"] == pytest.approx(1.001, abs=1e-6)

    # Nested inside notch with 0.999 mm gap -> FAIL
    out_fail = {
        "placements": [
            {"set_id": 1, "piece_id": "L", "vertices": L_poly},
            {"set_id": 1, "piece_id": "B", "vertices": [[40.999, 41.001], [140.999, 41.001], [140.999, 141.001], [40.999, 141.001]]},
        ]
    }
    res_fail = _assert_parity(tmp_path, inp, out_fail)
    assert res_fail["valid"] is False
    assert res_fail["min_clearance_mm"] == pytest.approx(0.999, abs=1e-6)


def test_concave_C_and_star_notch_nesting(tmp_path: pathlib.Path) -> None:
    # C-shape with cavity x in [20, 180], y in [20, 180] open on right
    C_poly = [[0, 0], [180, 0], [180, 20], [20, 20], [20, 180], [180, 180], [180, 200], [0, 200]]
    inp_c = {
        "L": 1000,
        "W": 1000,
        "pieces": [
            {"id": "C", "quantity": 1, "vertices": C_poly},
            {"id": "D", "quantity": 1, "radius": 50},
        ],
    }
    # Circle centered at (100, 100) r=50 -> closest C edge is 80 mm away -> clearance = 30 mm
    out_c = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "vertices": C_poly},
            {"set_id": 1, "piece_id": "D", "center": [100.0, 100.0]},
        ]
    }
    res_c = _assert_parity(tmp_path, inp_c, out_c)
    assert res_c["valid"] is True
    assert res_c["min_clearance_mm"] == pytest.approx(30.0, abs=1e-6)

    # Circle pushed into solid bottom arm of C -> dist = 0 -> FAIL
    out_c_fail = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "vertices": C_poly},
            {"set_id": 1, "piece_id": "D", "center": [100.0, 69.0]},
        ]
    }
    res_c_fail = _assert_parity(tmp_path, inp_c, out_c_fail)
    assert res_c_fail["valid"] is False
    assert res_c_fail["min_clearance_mm"] == pytest.approx(0.0, abs=1e-7)


def test_piece_strictly_inside_polygon_interior_must_fail(tmp_path: pathlib.Path) -> None:
    big = [[0, 0], [300, 0], [300, 300], [0, 300]]
    tiny = [[0, 0], [20, 0], [20, 20], [0, 20]]
    inp = {
        "L": 1000,
        "W": 1000,
        "pieces": [
            {"id": "BIG", "quantity": 1, "vertices": big},
            {"id": "TINY", "quantity": 1, "vertices": tiny},
        ],
    }
    # No edges intersect, boundary distance is 140 mm, yet TINY is strictly inside BIG -> dist=0 FAIL!
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "BIG", "vertices": big},
            {"set_id": 1, "piece_id": "TINY", "vertices": [[140, 140], [160, 140], [160, 160], [140, 160]]},
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert res["min_clearance_mm"] == 0.0
    assert any(e["code"] == "CLEARANCE_VIOLATION" for e in res["errors"])


# ---------------------------------------------------------------------------
# 5. Fabric boundary checks (touching edges PASS, exceeding FAIL)
# ---------------------------------------------------------------------------

def test_fabric_bounds_touching_pass_exceeding_fail(tmp_path: pathlib.Path) -> None:
    sq = [[0, 0], [100, 0], [100, 100], [0, 100]]
    inp = {
        "L": 500,
        "W": 300,
        "pieces": [
            {"id": "S", "quantity": 2, "vertices": sq},
            {"id": "C", "quantity": 1, "radius": 50},
        ],
    }
    # Touching x=0, y=0 AND touching x=L=500, y=W=300 AND circle touching y=0 & y=300? (r=50 touches y=0)
    out_pass = {
        "placements": [
            {"set_id": 1, "piece_id": "S", "vertices": [[0, 0], [100, 0], [100, 100], [0, 100]]},
            {"set_id": 1, "piece_id": "S", "vertices": [[400, 200], [500, 200], [500, 300], [400, 300]]},
            {"set_id": 1, "piece_id": "C", "center": [250, 50]},
        ]
    }
    res_pass = _assert_parity(tmp_path, inp, out_pass)
    assert res_pass["valid"] is True

    # Exceeding L by 0.001 mm -> FAIL
    out_fail_x = {
        "placements": [
            {"set_id": 1, "piece_id": "S", "vertices": [[0, 0], [100, 0], [100, 100], [0, 100]]},
            {"set_id": 1, "piece_id": "S", "vertices": [[400.001, 200], [500.001, 200], [500.001, 300], [400.001, 300]]},
            {"set_id": 1, "piece_id": "C", "center": [250, 50]},
        ]
    }
    res_fx = _assert_parity(tmp_path, inp, out_fail_x)
    assert res_fx["valid"] is False
    assert any(e["code"] == "OUT_OF_BOUNDS" for e in res_fx["errors"])

    # Circle exceeding y < 0 by 0.001 mm -> FAIL
    out_fail_c = {
        "placements": [
            {"set_id": 1, "piece_id": "S", "vertices": [[0, 0], [100, 0], [100, 100], [0, 100]]},
            {"set_id": 1, "piece_id": "S", "vertices": [[400, 200], [500, 200], [500, 300], [400, 300]]},
            {"set_id": 1, "piece_id": "C", "center": [250, 49.999]},
        ]
    }
    res_fc = _assert_parity(tmp_path, inp, out_fail_c)
    assert res_fc["valid"] is False
    assert any(e["code"] == "OUT_OF_BOUNDS" for e in res_fc["errors"])


# ---------------------------------------------------------------------------
# 6. Circle-Circle & Circle-Polygon edge cases
# ---------------------------------------------------------------------------

def test_circle_circle_touching_and_clearance(tmp_path: pathlib.Path) -> None:
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "C", "quantity": 2, "radius": 50}]}
    # Touching (center dist = 100, gap = 0) -> FAIL
    out_touch = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "center": [100.0, 100.0]},
            {"set_id": 1, "piece_id": "C", "center": [200.0, 100.0]},
        ]
    }
    res_t = _assert_parity(tmp_path, inp, out_touch)
    assert res_t["valid"] is False
    assert res_t["min_clearance_mm"] == 0.0

    # Gap = 0.999998 -> FAIL
    out_near_fail = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "center": [100.0, 100.0]},
            {"set_id": 1, "piece_id": "C", "center": [200.999998, 100.0]},
        ]
    }
    res_nf = _assert_parity(tmp_path, inp, out_near_fail)
    assert res_nf["valid"] is False

    # Gap = 1.000001 -> PASS
    out_pass = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "center": [100.0, 100.0]},
            {"set_id": 1, "piece_id": "C", "center": [201.000001, 100.0]},
        ]
    }
    res_p = _assert_parity(tmp_path, inp, out_pass)
    assert res_p["valid"] is True
    assert res_p["min_clearance_mm"] == pytest.approx(1.000001, abs=1e-7)


def test_tiny_polygon_inside_big_circle_must_fail(tmp_path: pathlib.Path) -> None:
    tri = [[0, 0], [10, 0], [5, 10]]
    inp = {
        "L": 1000,
        "W": 1000,
        "pieces": [
            {"id": "C", "quantity": 1, "radius": 200},
            {"id": "T", "quantity": 1, "vertices": tri},
        ],
    }
    # Triangle is completely inside circle, NOT containing circle center (300,300)
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "C", "center": [300.0, 300.0]},
            {"set_id": 1, "piece_id": "T", "vertices": [[350.0, 350.0], [360.0, 350.0], [355.0, 360.0]]},
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert res["min_clearance_mm"] == 0.0


def test_circle_inside_big_polygon_must_fail(tmp_path: pathlib.Path) -> None:
    big = [[0, 0], [500, 0], [500, 500], [0, 500]]
    inp = {
        "L": 1000,
        "W": 1000,
        "pieces": [
            {"id": "BIG", "quantity": 1, "vertices": big},
            {"id": "C", "quantity": 1, "radius": 10},
        ],
    }
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "BIG", "vertices": big},
            {"set_id": 1, "piece_id": "C", "center": [250.0, 250.0]},
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is False
    assert res["min_clearance_mm"] == 0.0


# ---------------------------------------------------------------------------
# 7. All-or-nothing multi-set & incomplete-set semantics (matches BTC web)
# ---------------------------------------------------------------------------

def test_all_or_nothing_invalid_set_zeroes_n(tmp_path: pathlib.Path, btc_example_input: dict) -> None:
    # Set 1 valid, Set 2 has internal overlap (BTC Case C) -> valid=False, n=0, raw_set_count=2, invalid=[2]
    out_c = {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"set_id": 1, "piece_id": "R1", "vertices": [[180, 0], [180, 60], [100, 60], [100, 0]]},
            {"set_id": 1, "piece_id": "C1", "center": [260, 50]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[400, 0], [460, 0], [460, 80], [400, 80]]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[410, 0], [470, 0], [470, 80], [410, 80]]},
            {"set_id": 2, "piece_id": "C1", "center": [660, 50]},
        ]
    }
    res_c = _assert_parity(tmp_path, btc_example_input, out_c)
    assert res_c["valid"] is False
    assert res_c["n"] == 0
    assert res_c["raw_set_count"] == 2
    assert res_c["invalid_set_ids"] == [2]
    assert res_c["waste_area"] == pytest.approx(9_000_000.0)
    assert res_c["utilization"] == 0.0

    # Cross-set 0.5 mm violation between Set 1 C1 and Set 2 R1 (BTC Case D) -> invalid=[1, 2]
    out_d = {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"set_id": 1, "piece_id": "R1", "vertices": [[180, 0], [180, 60], [100, 60], [100, 0]]},
            {"set_id": 1, "piece_id": "C1", "center": [260, 50]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[310.5, 0], [370.5, 0], [370.5, 80], [310.5, 80]]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[580, 0], [580, 60], [500, 60], [500, 0]]},
            {"set_id": 2, "piece_id": "C1", "center": [660, 50]},
        ]
    }
    res_d = _assert_parity(tmp_path, btc_example_input, out_d)
    assert res_d["valid"] is False
    assert res_d["n"] == 0
    assert res_d["invalid_set_ids"] == [1, 2]
    assert res_d["min_clearance_mm"] == pytest.approx(0.5, abs=1e-6)

    # Incomplete Set 2 missing 1 R1 (BTC Case E) -> valid=False, n=0, invalid=[2]
    out_e = {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "vertices": [[0, 0], [60, 0], [60, 80], [0, 80]]},
            {"set_id": 1, "piece_id": "R1", "vertices": [[180, 0], [180, 60], [100, 60], [100, 0]]},
            {"set_id": 1, "piece_id": "C1", "center": [260, 50]},
            {"set_id": 2, "piece_id": "R1", "vertices": [[400, 0], [460, 0], [460, 80], [400, 80]]},
            {"set_id": 2, "piece_id": "C1", "center": [660, 50]},
        ]
    }
    res_e = _assert_parity(tmp_path, btc_example_input, out_e)
    assert res_e["valid"] is False
    assert res_e["n"] == 0
    assert res_e["invalid_set_ids"] == [2]
    assert any(e["code"] == "INCOMPLETE_SET" for e in res_e["errors"])


# ---------------------------------------------------------------------------
# 8. Collinear vertices, SVG export, and all 25 Synthetic Edge Cases + Mock Solver
# ---------------------------------------------------------------------------

def test_collinear_vertices_preserved_valid(tmp_path: pathlib.Path) -> None:
    poly = [[0.0, 0.0], [50.0, 0.0], [100.0, 0.0], [100.0, 60.0], [50.0, 60.0], [0.0, 60.0]]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "COL", "quantity": 1, "vertices": poly}]}
    placed = _rot_trans(poly, 23.5, 200.0, 200.0)
    out = {"placements": [{"set_id": 1, "piece_id": "COL", "vertices": placed}]}
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is True
    assert res["set_area"] == pytest.approx(6000.0, abs=1e-9)


def test_svg_exporter_axis_flip_and_native_circle(btc_example_input: dict, btc_example_valid_2sets: dict) -> None:
    svg_str = export_svg(
        btc_example_input,
        btc_example_valid_2sets,
        color_mode="set",
        show_grid=True,
        show_clearance=True,
    )
    root = ET.fromstring(svg_str)
    ns = {"svg": "http://www.w3.org/2000/svg"}

    # Native <circle> tags for C1 (2 circles in pieces group + 2 in clearance-halos)
    pieces_group = root.find(".//svg:g[@id='pieces']", ns)
    assert pieces_group is not None
    circles = pieces_group.findall("svg:circle", ns)
    polygons = pieces_group.findall("svg:polygon", ns)
    assert len(circles) == 2
    assert len(polygons) == 4

    # Verify Y-axis flip: fabric (260, 50) on W=1500 -> cy_svg = 1500 - 50 = 1450
    c0 = circles[0]
    assert float(c0.attrib["cx"]) == pytest.approx(260.0, abs=1e-4)
    assert float(c0.attrib["cy"]) == pytest.approx(1450.0, abs=1e-4)
    assert float(c0.attrib["r"]) == pytest.approx(50.0, abs=1e-4)

    # Verify polygon Y-axis flip: first vertex (0, 0) -> (0, 1500)
    pts = polygons[0].attrib["points"].split()
    x0, y0 = map(float, pts[0].split(","))
    assert x0 == pytest.approx(0.0, abs=1e-4)
    assert y0 == pytest.approx(1500.0, abs=1e-4)


def test_all_25_synthetic_cases_end_to_end_and_parity(tmp_path: pathlib.Path) -> None:
    manifest_path = SYNTHETIC_DIR / "manifest.json"
    assert manifest_path.exists(), "Run tests/generate_synthetic.py first."
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    assert manifest["count"] == 25

    for entry in manifest["cases"]:
        case_path = SYNTHETIC_DIR / entry["file"]
        inp = json.loads(case_path.read_text(encoding="utf-8"))
        sol = solve_mock(inp, time_limit=2.0, seed=42, strategy="auto")
        res = _assert_parity(tmp_path, inp, sol)
        assert res["valid"] is True, f"Mock solver produced invalid layout on {entry['file']}: {res['errors']}"
        if entry["category"] == "impossible_n0":
            assert res["n"] == 0
        elif entry["file"] == "syn_16_micro_pieces_high_n.json":
            assert res["n"] >= 100, f"Expected high-density n>=100, got {res['n']}"


def test_syn14_diagonal_bar_with_corner_triangles_feasible(tmp_path: pathlib.Path) -> None:
    """Proves syn_14_diag_only_rotation.json has valid n=1 using 45 deg rotation + corner tucking."""
    inp = json.loads((SYNTHETIC_DIR / "syn_14_diag_only_rotation.json").read_text(encoding="utf-8"))
    bar = inp["pieces"][0]["vertices"]
    tri = inp["pieces"][1]["vertices"]

    # Rotate 1250x120 bar by 45 deg and shift its min_x, min_y to (10, 10)
    bar_rot = _rot_trans(bar, 45.0, 0.0, 0.0)
    min_x = min(p[0] for p in bar_rot)
    min_y = min(p[1] for p in bar_rot)
    bar_placed = [[x - min_x + 10.0, y - min_y + 10.0] for x, y in bar_rot]

    # Tuck 220x220 triangles into opposite corners (top-left rotated -90 deg, bottom-right rotated +90 deg)
    tri_tl = _rot_trans(tri, -90.0, 0.0, 1000.0)
    tri_br = _rot_trans(tri, 90.0, 1000.0, 0.0)

    out = {
        "placements": [
            {"set_id": 1, "piece_id": "Diag_bar", "vertices": bar_placed},
            {"set_id": 1, "piece_id": "Corner_tri", "vertices": tri_tl},
            {"set_id": 1, "piece_id": "Corner_tri", "vertices": tri_br},
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is True
    assert res["n"] == 1
    assert res["min_clearance_mm"] > 100.0


def test_schema_and_type_mismatch_errors(tmp_path: pathlib.Path, btc_example_input: dict) -> None:
    # Polygon given center instead of vertices, circle given vertices, unknown piece_id, non-int set_id
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "R1", "center": [100, 100]},
            {"set_id": 1, "piece_id": "C1", "vertices": [[0, 0], [10, 0], [10, 10]]},
            {"set_id": 2, "piece_id": "NO_SUCH_PIECE", "center": [50, 50]},
            {"set_id": 1.5, "piece_id": "C1", "center": [50, 50]},
        ]
    }
    res = _assert_parity(tmp_path, btc_example_input, out)
    assert res["valid"] is False
    assert res["n"] == 0
    codes = {e["code"] for e in res["errors"]}
    assert "GEOMETRY_TYPE_MISMATCH" in codes
    assert "UNKNOWN_PIECE_ID" in codes
    assert "INVALID_SCHEMA" in codes


def test_python_cli_json_matches_api(tmp_path: pathlib.Path, btc_example_input: dict, btc_example_valid_2sets: dict) -> None:
    in_f = tmp_path / "in.json"
    out_f = tmp_path / "out.json"
    in_f.write_text(json.dumps(btc_example_input), encoding="utf-8")
    out_f.write_text(json.dumps(btc_example_valid_2sets), encoding="utf-8")
    proc = subprocess.run(
        [sys.executable, str(REPO_ROOT / "checker" / "exact_checker.py"), "--input", str(in_f), "--output", str(out_f), "--json"],
        capture_output=True,
        text=True,
        check=False,
    )
    assert proc.returncode == 0
    cli_res = json.loads(proc.stdout)
    api_res = check_solution(btc_example_input, btc_example_valid_2sets)
    assert cli_res == api_res


def test_ortho90_rotation_mode_policy(tmp_path: pathlib.Path) -> None:
    tri = [[0.0, 0.0], [120.0, 0.0], [35.0, 95.0]]
    inp = {"L": 1000, "W": 1000, "pieces": [{"id": "T", "quantity": 1, "vertices": tri}]}

    # Exact 90-degree rotation must pass both free and ortho90 (Python & C++20 parity)
    out_90 = {"placements": [{"set_id": 1, "piece_id": "T", "vertices": _rot_trans(tri, 90.0, 300.0, 300.0)}]}
    res_90 = _assert_parity(tmp_path, inp, out_90, rotation_mode="ortho90")
    assert res_90["valid"] is True and res_90["n"] == 1

    # Arbitrary 37.4-degree rotation must pass free, but fail ortho90 with ROTATION_POLICY_VIOLATION
    out_37 = {"placements": [{"set_id": 1, "piece_id": "T", "vertices": _rot_trans(tri, 37.4, 300.0, 300.0)}]}
    res_free = _assert_parity(tmp_path, inp, out_37, rotation_mode="free")
    res_ortho = _assert_parity(tmp_path, inp, out_37, rotation_mode="ortho90")
    assert res_free["valid"] is True and res_free["n"] == 1
    assert res_ortho["valid"] is False and res_ortho["n"] == 0
    assert any(e["code"] == "ROTATION_POLICY_VIOLATION" for e in res_ortho["errors"])


def test_unicode_piece_id_escaped_json_parity(tmp_path: pathlib.Path) -> None:
    inp = {
        "L": 1000,
        "W": 1000,
        "pieces": [{"id": "Thân_trước_1", "quantity": 1, "vertices": [[0, 0], [100, 0], [100, 80], [0, 80]]}],
    }
    out = {
        "placements": [
            {"set_id": 1, "piece_id": "Thân_trước_1", "vertices": [[10, 10], [110, 10], [110, 90], [10, 90]]}
        ]
    }
    res = _assert_parity(tmp_path, inp, out)
    assert res["valid"] is True and res["n"] == 1


def test_exact_tangent_circle_and_tight_kerf_grid(tmp_path: pathlib.Path) -> None:
    # Circle diameter == W (r=750 on W=1500) touching both y=0 and y=W
    inp_c = {"L": 6000, "W": 1500, "pieces": [{"id": "C750", "quantity": 1, "radius": 750}]}
    out_c = {
        "placements": [
            {"set_id": 1, "piece_id": "C750", "center": [750.0, 750.0]},
            {"set_id": 2, "piece_id": "C750", "center": [2251.0, 750.0]},
            {"set_id": 3, "piece_id": "C750", "center": [3752.0, 750.0]},
        ]
    }
    res_c = _assert_parity(tmp_path, inp_c, out_c)
    assert res_c["valid"] is True and res_c["n"] == 3
    assert res_c["min_clearance_mm"] == pytest.approx(1.0, abs=1e-7)

    # Exact 5x2 grid of 100x100 tiles on L=504, W=201 -> optimal n=5
    inp_g = {"L": 504, "W": 201, "pieces": [{"id": "T", "quantity": 2, "vertices": [[0, 0], [100, 0], [100, 100], [0, 100]]}]}
    pls = []
    for col in range(5):
        x0 = col * 101.0
        for row in range(2):
            y0 = row * 101.0
            pls.append({
                "set_id": col + 1,
                "piece_id": "T",
                "vertices": [[x0, y0], [x0 + 100.0, y0], [x0 + 100.0, y0 + 100.0], [x0, y0 + 100.0]],
            })
    res_g = _assert_parity(tmp_path, inp_g, {"placements": pls})
    assert res_g["valid"] is True and res_g["n"] == 5
    assert res_g["min_clearance_mm"] == pytest.approx(1.0, abs=1e-7)
