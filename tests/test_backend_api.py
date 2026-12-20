"""Adversarial API checks from the QA audit (BUG-05/06/09/15/17): bad input must give 4xx, never 500."""

import json

import pytest

pytest.importorskip("fastapi")
pytest.importorskip("httpx")

from fastapi.testclient import TestClient  # noqa: E402

from web.backend.main import app  # noqa: E402

client = TestClient(app, raise_server_exceptions=False)

SQ = [[0, 0], [10, 0], [10, 10], [0, 10]]


def _inp(**piece):
    p = {"id": "A", "quantity": 1, "vertices": SQ}
    p.update(piece)
    p = {k: v for k, v in p.items() if v is not None}
    return {"L": 100, "W": 50, "pieces": [p]}


BAD_INPUTS = [
    _inp(vertices=["a", "b", "c"]),
    _inp(vertices=[[0], [1], [2]]),
    _inp(quantity=0),
    _inp(quantity=-3),
    _inp(quantity=None),
    {"L": True, "W": 50, "pieces": [{"id": "A", "quantity": 1, "vertices": SQ}]},
    {"L": 100, "W": 50, "pieces": [{"id": "A", "quantity": 1, "vertices": SQ}, {"id": "A", "quantity": 1, "radius": 3}]},
    _inp(vertices=None, radius="nan"),
    _inp(vertices=[[0, 0], [5, 5], [10, 10]]),
    _inp(radius=4),
]


@pytest.mark.parametrize("bad", BAD_INPUTS)
def test_inspect_rejects_bad_schema(bad):
    r = client.post("/api/inspect-input", json={"input_data": bad})
    assert r.status_code == 400, r.text


@pytest.mark.parametrize("path", ["/api/inspect-input", "/api/solve-stream", "/api/jobs", "/api/export/svg", "/api/verify"])
def test_malformed_json_body_is_400(path):
    r = client.post(path, content=b"{bad", headers={"content-type": "application/json"})
    assert r.status_code == 400, (path, r.status_code, r.text)


@pytest.mark.parametrize("field", ["time_limit", "threads", "seed"])
def test_non_numeric_solver_params_are_400(field):
    r = client.post("/api/jobs", json={"input_data": _inp(), field: "abc"})
    assert r.status_code == 400, r.text


def test_utf8_bom_upload_is_accepted():
    raw = b"\xef\xbb\xbf" + json.dumps(_inp()).encode("utf-8")
    r = client.post("/api/inspect-input", files={"file": ("bom.json", raw, "application/json")})
    assert r.status_code == 200, r.text


def test_n_max_zero_when_piece_cannot_fit():
    r = client.post("/api/inspect-input", json={"input_data": {"L": 6000, "W": 1500, "pieces": [
        {"id": "big", "quantity": 1, "vertices": [[0, 0], [1600, 0], [1600, 1600], [0, 1600]]}]}})
    assert r.status_code == 200 and r.json()["summary"]["n_max"] == 0


def test_verify_multipart_honours_rotation_mode():
    inp = {"L": 100, "W": 100, "pieces": [{"id": "T", "quantity": 1, "vertices": [[0, 0], [20, 0], [0, 10]]}]}
    # the triangle rotated by 45 degrees: valid in free mode, a policy violation in ortho90
    c = s = 2 ** -0.5
    verts = [[50 + x * c - y * s, 50 + x * s + y * c] for x, y in inp["pieces"][0]["vertices"]]
    out = {"placements": [{"set_id": 1, "piece_id": "T", "vertices": verts}]}
    files = {"input_file": ("i.json", json.dumps(inp), "application/json"),
             "output_file": ("o.json", json.dumps(out), "application/json")}
    free = client.post("/api/verify", files=files, data={"rotation_mode": "free"}).json()
    ortho = client.post("/api/verify", files=files, data={"rotation_mode": "ortho90"}).json()
    assert free["check_result"]["valid"] is True
    assert ortho["check_result"]["valid"] is False


def test_spa_does_not_serve_files_outside_dist():
    r = client.get("/../backend/main.py")
    assert "FastAPI" not in r.text


def test_foreign_site_cannot_post_to_local_server():
    # BUG-17: a multipart POST needs no CORS preflight, so the server itself must refuse it
    files = {"file": ("i.json", json.dumps(_inp()), "application/json")}
    evil = client.post("/api/inspect-input", files=files, headers={"Origin": "https://evil.example"})
    assert evil.status_code == 403
    same = client.post("/api/inspect-input", files=files, headers={"Origin": "http://testserver"})
    assert same.status_code == 200
    vite = client.post("/api/inspect-input", files=files, headers={"Origin": "http://localhost:5173"})
    assert vite.status_code == 200


def test_cors_preflight_rejects_foreign_origin():
    r = client.options("/api/solve-stream", headers={
        "Origin": "https://evil.example",
        "Access-Control-Request-Method": "POST",
        "Access-Control-Request-Headers": "content-type",
    })
    assert r.headers.get("access-control-allow-origin") is None


def test_large_layout_uses_cpp_checker_with_same_verdict():
    from checker.exact_checker import check_solution as py_check
    from web.backend import adapters

    if adapters.find_checker_binary() is None:
        pytest.skip("build/checker_bin not built")
    inp = {"L": 6000, "W": 1500, "pieces": [{"id": "Q", "quantity": 1, "vertices": [[0, 0], [5, 0], [5, 5], [0, 5]]}]}
    pls = [{"set_id": i * 60 + j + 1, "piece_id": "Q",
            "vertices": [[x, y], [x + 5, y], [x + 5, y + 5], [x, y + 5]]}
           for i in range(100) for j in range(60) for x, y in [(i * 6.0, j * 6.0)]]
    assert len(pls) > adapters.LARGE_LAYOUT_PLACEMENTS
    out = {"placements": pls}
    fast = adapters.run_check_solution(inp, out)
    ref = py_check(inp, out)
    assert (fast["valid"], fast["n"]) == (ref["valid"], ref["n"]) == (True, 6000)
    assert fast["min_clearance_mm"] == pytest.approx(ref["min_clearance_mm"], abs=1e-9)
    assert fast["tightest_gap"] is None and fast["tightest_gap_skipped"] is True


def test_solve_stream_sends_final_layout_once():
    from web.backend.adapters import find_solver_binary

    if find_solver_binary() is None:
        pytest.skip("build/solver not built")
    body = {"input_data": {"L": 101, "W": 50, "pieces": [
        {"id": "S", "quantity": 2, "vertices": [[0, 0], [50, 0], [50, 50], [0, 50]]}]}, "time_limit": 2}
    events, ev = [], None
    with client.stream("POST", "/api/solve-stream", json=body) as r:
        for line in r.iter_lines():
            if line.startswith("event:"):
                ev = line[6:].strip()
            elif line.startswith("data:"):
                events.append((ev, json.loads(line[5:])))
                if ev in ("complete", "error"):
                    break
    layouts = [d for e, d in events if e == "layout"]
    done = [d for e, d in events if e == "complete"][0]
    assert layouts and layouts[-1]["placements"]
    assert done["placements_in_last_layout"] is True and done["placements"] is None
    assert done["check_result"]["valid"] is True and done["check_result"]["n"] == 1
