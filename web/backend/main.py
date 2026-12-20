"""
MarkerFlow Studio — FastAPI Backend Server.
Serves REST + SSE real-time optimization telemetry, Zero-Friction Solver & Checker adapters,
independent solution verification, competition-spec JSON/SVG exports, and offline frontend build.
"""

from __future__ import annotations

import asyncio
import json
import math
import os
import shutil
import subprocess
import sys
import tempfile
import time
import uuid
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, AsyncGenerator, Dict, List, Optional
from urllib.parse import urlsplit

from fastapi import FastAPI, File, Form, HTTPException, Query, Request, UploadFile
from fastapi.middleware.cors import CORSMiddleware
from fastapi.responses import FileResponse, JSONResponse, Response, StreamingResponse
from fastapi.staticfiles import StaticFiles

# Support running directly via `python web/backend/main.py` as well as `uvicorn web.backend.main:app`
if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
    from web.backend.adapters import (
        REPO_ROOT,
        WEB_DIR,
        get_engine_info,
        launch_solver_subprocess,
        read_output_json_safe,
        read_progress_jsonl_safe,
        run_check_solution,
        run_export_svg,
    )
    from web.backend.geometry import is_circle_piece, summarize_input
    from checker.exact_checker import _parse_input_specs as parse_input_specs
else:
    from .adapters import (
        REPO_ROOT,
        WEB_DIR,
        get_engine_info,
        launch_solver_subprocess,
        read_output_json_safe,
        read_progress_jsonl_safe,
        run_check_solution,
        run_export_svg,
    )
    from .geometry import is_circle_piece, summarize_input
    from checker.exact_checker import _parse_input_specs as parse_input_specs  # repo root put on sys.path by .adapters

SAMPLES_DIR = WEB_DIR / "samples"
FRONTEND_DIST = WEB_DIR / "frontend" / "dist"


def _resolve_runs_dir() -> Path:
    if os.environ.get("VERCEL") or os.environ.get("MARKERFLOW_TMP_RUNS"):
        d = Path(tempfile.gettempdir()) / "markerflow_runs"
        d.mkdir(parents=True, exist_ok=True)
        return d
    default_dir = Path(__file__).resolve().parent / "runs"
    try:
        default_dir.mkdir(parents=True, exist_ok=True)
        return default_dir
    except OSError:
        d = Path(tempfile.gettempdir()) / "markerflow_runs"
        d.mkdir(parents=True, exist_ok=True)
        return d


RUNS_DIR = _resolve_runs_dir()


app = FastAPI(
    title="MarkerFlow Studio API",
    version="1.0.0",
    description="Offline CAD Marker Making Solver, Real-time Telemetry & Exact 1mm Clearance Verifier",
)

IS_PUBLIC_DEPLOY = bool(os.environ.get("VERCEL"))
# BUG-17: a local server only serves its own UI (same origin) and the Vite dev server.
LOCAL_DEV_ORIGINS = [
    "http://127.0.0.1:8000",
    "http://localhost:8000",
    "http://127.0.0.1:5173",
    "http://localhost:5173",
]

app.add_middleware(
    CORSMiddleware,
    allow_origins=["*"] if IS_PUBLIC_DEPLOY else LOCAL_DEV_ORIGINS,
    # wildcard origin + credentials is invalid CORS; the UI is same-origin and uses no cookies
    allow_credentials=False,
    allow_methods=["*"],
    allow_headers=["*"],
)


@app.middleware("http")
async def _block_cross_site_writes(request: Request, call_next):
    """CORS alone does not stop a foreign page from sending a form/multipart POST (no preflight),
    which would start solver jobs on a local workstation. Refuse writes from other origins."""
    origin = request.headers.get("origin")
    if (
        not IS_PUBLIC_DEPLOY
        and origin
        and request.method not in ("GET", "HEAD", "OPTIONS")
        and urlsplit(origin).netloc != request.headers.get("host", "")
        and origin not in LOCAL_DEV_ORIGINS
    ):
        return JSONResponse({"detail": "Cross-site request blocked."}, status_code=403)
    return await call_next(request)


@dataclass
class JobState:
    job_id: str
    label: str
    sample_id: Optional[str]
    input_data: Dict[str, Any]
    summary: Dict[str, Any]
    time_limit: float
    threads: int
    strategy: str
    seed: int
    engine: str
    engine_is_native: bool
    run_dir: Path
    input_path: Path
    output_path: Path
    progress_path: Path
    rotation_mode: str = "free"
    created_at: float = field(default_factory=time.time)
    started_monotonic: float = field(default_factory=time.monotonic)
    elapsed_ms: int = 0
    status: str = "running"  # running | completed | stopped | error
    stop_requested: bool = False
    error_message: Optional[str] = None
    process: Optional[subprocess.Popen[bytes]] = None
    progress_events: List[Dict[str, Any]] = field(default_factory=list)
    latest_placements: List[Dict[str, Any]] = field(default_factory=list)
    best_n: int = 0
    check_result: Optional[Dict[str, Any]] = None
    subscribers: List[asyncio.Queue[Optional[Dict[str, Any]]]] = field(default_factory=list)
    done_event: asyncio.Event = field(default_factory=asyncio.Event)

    def broadcast(self, event_type: str, data: Dict[str, Any]) -> None:
        msg = {"event": event_type, "data": data}
        for q in list(self.subscribers):
            try:
                q.put_nowait(msg)
            except asyncio.QueueFull:
                pass

    def close_subscribers(self) -> None:
        for q in list(self.subscribers):
            try:
                q.put_nowait(None)
            except asyncio.QueueFull:
                pass


JOBS: Dict[str, JobState] = {}
_SAMPLE_META_CACHE: Dict[str, Dict[str, Any]] = {}

MAX_UPLOAD_BYTES = 10 * 1024 * 1024  # BUG-05: cap request/upload size (10 MB)
MAX_JOBS_KEPT = 50                   # BUG-17: finished /api/jobs kept in memory + on disk


def _decode_json_bytes(raw: bytes, what: str) -> Any:
    if len(raw) > MAX_UPLOAD_BYTES:
        raise HTTPException(status_code=413, detail=f"{what} is larger than {MAX_UPLOAD_BYTES // (1024 * 1024)} MB.")
    try:
        # utf-8-sig: accept the BOM written by Windows Notepad / PowerShell (BUG-06)
        return json.loads(raw.decode("utf-8-sig"))
    except (UnicodeDecodeError, ValueError) as exc:
        raise HTTPException(status_code=400, detail=f"Invalid JSON in {what}: {exc}")


async def _read_upload_json(upload: UploadFile, what: str) -> Any:
    return _decode_json_bytes(await upload.read(MAX_UPLOAD_BYTES + 1), what)


async def _read_body_json(request: Request) -> Dict[str, Any]:
    body = _decode_json_bytes(await request.body(), "request body")
    if not isinstance(body, dict):
        raise HTTPException(status_code=400, detail="Request body must be a JSON object.")
    return body


def _read_sample_json(path: Path) -> Any:
    return json.loads(path.read_text(encoding="utf-8-sig"))


def _as_finite_float(name: str, value: Any) -> float:
    try:
        if isinstance(value, bool):
            raise ValueError
        out = float(value)
    except (TypeError, ValueError):
        raise HTTPException(status_code=400, detail=f"'{name}' must be a number.")
    if not math.isfinite(out):
        raise HTTPException(status_code=400, detail=f"'{name}' must be a finite number.")
    return out


def _as_int(name: str, value: Any) -> int:
    out = _as_finite_float(name, value)
    if out != int(out):
        raise HTTPException(status_code=400, detail=f"'{name}' must be an integer.")
    return int(out)


def _validate_input_schema(data: Any) -> Dict[str, Any]:
    """Same strict rules as the exact checker (BUG-05): finite non-bool numbers, integer
    quantity >= 1, unique ids, exactly one of vertices/radius, [x, y] vertices, area > 0."""
    try:
        _, _, specs, _ = parse_input_specs(data)
    except ValueError as exc:
        raise HTTPException(status_code=400, detail=str(exc))
    if not specs:
        raise HTTPException(status_code=400, detail="'pieces' must be a non-empty array.")
    for pid, spec in specs.items():
        if not spec.is_circle and spec.area <= 1e-9:
            raise HTTPException(status_code=400, detail=f"Polygon piece '{pid}' has zero area (collinear vertices).")
    return data


def _prune_finished_jobs() -> None:
    finished = [jid for jid, j in JOBS.items() if j.status != "running"]
    for jid in finished[: max(0, len(JOBS) - MAX_JOBS_KEPT)]:
        job = JOBS.pop(jid, None)
        if job is not None:
            shutil.rmtree(job.run_dir, ignore_errors=True)


def _sanitize_placements_for_export(
    input_data: Dict[str, Any],
    placements: List[Dict[str, Any]],
) -> List[Dict[str, Any]]:
    """Ensure exported JSON matches the competition spec 100% strictly with no extra fields."""
    piece_map = {str(p["id"]): p for p in input_data.get("pieces", [])}
    clean: List[Dict[str, Any]] = []
    for pl in placements:
        pid = str(pl["piece_id"])
        sid = int(pl["set_id"])
        spec = piece_map.get(pid)
        if spec and is_circle_piece(spec) and "center" in pl:
            clean.append({
                "set_id": sid,
                "piece_id": pid,
                "center": [float(pl["center"][0]), float(pl["center"][1])],
            })
        elif "vertices" in pl:
            clean.append({
                "set_id": sid,
                "piece_id": pid,
                "vertices": [[float(v[0]), float(v[1])] for v in pl["vertices"]],
            })
    return clean


def _sample_roots() -> List[tuple[str, str, Path]]:
    roots: List[tuple[str, str, Path]] = []
    if SAMPLES_DIR.is_dir():
        roots.append(("curated", "Curated Samples", SAMPLES_DIR))
    synthetic_dir = REPO_ROOT / "tests" / "synthetic"
    if synthetic_dir.is_dir():
        roots.append(("synthetic", "Synthetic Tests", synthetic_dir))
    train_dir = REPO_ROOT / "data" / "ITHackathon" / "train"
    if train_dir.is_dir():
        roots.append(("train", "ITHackathon Train", train_dir))
    return roots


def _resolve_sample_path(sample_id: str) -> Path:
    parts = sample_id.split("/", 1)
    if len(parts) != 2:
        raise HTTPException(status_code=404, detail=f"Invalid sample_id '{sample_id}'.")
    prefix, filename = parts
    # Prevent path traversal
    if ".." in filename or "/" in filename or "\\" in filename:
        raise HTTPException(status_code=400, detail="Invalid sample filename.")
    for pfx, _, directory in _sample_roots():
        if pfx == prefix:
            target = (directory / filename).resolve()
            if target.parent == directory.resolve() and target.is_file():
                return target
    raise HTTPException(status_code=404, detail=f"Sample '{sample_id}' not found.")


def _get_sample_meta(prefix: str, group: str, path: Path) -> Dict[str, Any]:
    key = f"{prefix}/{path.name}"
    mtime = path.stat().st_mtime
    cached = _SAMPLE_META_CACHE.get(key)
    if cached and cached.get("_mtime") == mtime:
        return {k: v for k, v in cached.items() if k != "_mtime"}

    raw = _read_sample_json(path)
    summary = summarize_input(raw)
    meta = {
        "id": key,
        "name": path.stem.replace("_", " "),
        "filename": path.name,
        "group": group,
        "L": summary["L"],
        "W": summary["W"],
        "piece_types": summary["piece_types"],
        "total_pieces_per_set": summary["total_pieces_per_set"],
        "set_area": summary["set_area"],
        "n_max": summary["n_max"],
        "has_circles": summary["has_circles"],
        "has_concave": summary["has_concave"],
        "_mtime": mtime,
    }
    _SAMPLE_META_CACHE[key] = meta
    return {k: v for k, v in meta.items() if k != "_mtime"}


async def _monitor_job(job: JobState) -> None:
    """
    Tail progress.jsonl and output.json in real time while the solver runs,
    pushing SSE progress + live layout previews whenever n increases,
    then run Exact Checker on the best output at completion or early stop.
    """
    last_pos = 0
    last_out_mtime = 0.0
    last_pushed_n = -1

    try:
        while True:
            # 1. Read any newly appended complete lines from progress.jsonl (Windows retry-safe)
            if job.progress_path.is_file():
                new_records, last_pos = await asyncio.to_thread(
                    read_progress_jsonl_safe,
                    job.progress_path,
                    last_pos,
                )
                for rec in new_records:
                    job.progress_events.append(rec)
                    rec_n = int(rec.get("n", 0))
                    if rec_n > job.best_n:
                        job.best_n = rec_n
                    job.broadcast("progress", rec)

            # 2. Check if output.json was updated (Windows retry-safe atomic read)
            if job.output_path.is_file():
                try:
                    mtime = job.output_path.stat().st_mtime
                except OSError:
                    mtime = 0.0
                if mtime > last_out_mtime:
                    out_data = await asyncio.to_thread(read_output_json_safe, job.output_path)
                    if out_data is not None:
                        last_out_mtime = mtime
                        placements = out_data.get("placements", [])
                        set_ids = {pl.get("set_id") for pl in placements if isinstance(pl, dict)}
                        cur_n = len(set_ids)
                        if cur_n >= last_pushed_n and (cur_n > last_pushed_n or len(placements) > len(job.latest_placements)):
                            last_pushed_n = cur_n
                            job.best_n = max(job.best_n, cur_n)
                            job.latest_placements = placements
                            used = cur_n * job.summary["set_area"]
                            fabric_area = job.summary["fabric_area"]
                            job.broadcast("layout", {
                                "n": cur_n,
                                "ts_ms": int((time.monotonic() - job.started_monotonic) * 1000),
                                "waste_area": round(max(0.0, fabric_area - used), 4),
                                "utilization": round((used / fabric_area) if fabric_area > 0 else 0.0, 6),
                                "placements": placements,
                            })

            # 3. Check process exit
            if job.process is not None and job.process.poll() is not None:
                # Drain any final lines written just before exit
                if job.progress_path.is_file():
                    final_records, last_pos = await asyncio.to_thread(
                        read_progress_jsonl_safe,
                        job.progress_path,
                        last_pos,
                        4,
                        0.02,
                        True,
                    )
                    for rec in final_records:
                        job.progress_events.append(rec)
                        job.broadcast("progress", rec)
                break

            await asyncio.sleep(0.08)

        # Final read of best output.json (retry-safe on Windows)
        final_out = await asyncio.to_thread(read_output_json_safe, job.output_path)
        if final_out is not None:
            job.latest_placements = final_out.get("placements", [])

        # Run Exact Checker (in thread pool so event loop stays responsive)
        output_payload = {"placements": job.latest_placements}
        check_res = await asyncio.to_thread(
            run_check_solution,
            job.input_data,
            output_payload,
            job.rotation_mode,
        )
        job.check_result = check_res
        job.best_n = int(check_res.get("n", 0))
        job.elapsed_ms = int((time.monotonic() - job.started_monotonic) * 1000)

        if job.stop_requested:
            job.status = "stopped"
        else:
            rc = job.process.returncode if job.process else 0
            if rc != 0 and not job.latest_placements:
                stderr_txt = ""
                if job.process and job.process.stderr:
                    try:
                        stderr_txt = job.process.stderr.read().decode("utf-8", errors="replace")[:500]
                    except Exception:
                        pass
                job.status = "error"
                job.error_message = f"Solver exited with code {rc}. {stderr_txt}".strip()
            else:
                job.status = "completed"

        job.broadcast("complete", {
            "job_id": job.job_id,
            "status": job.status,
            "elapsed_ms": job.elapsed_ms,
            "engine": job.engine,
            "placements": job.latest_placements,
            "check_result": job.check_result,
            "error_message": job.error_message,
        })
    except Exception as exc:
        job.status = "error"
        job.error_message = str(exc)
        job.elapsed_ms = int((time.monotonic() - job.started_monotonic) * 1000)
        job.broadcast("error", {"message": str(exc)})
    finally:
        job.done_event.set()
        job.close_subscribers()


# ---------------------------------------------------------------------------
# API Endpoints
# ---------------------------------------------------------------------------

@app.get("/api/system")
async def api_system() -> Dict[str, Any]:
    info = get_engine_info()
    return {
        "app": "MarkerFlow Studio",
        "version": "1.0.0",
        "deployment_mode": "vercel" if os.environ.get("VERCEL") else "local",
        "solver_engine": info.solver_engine,
        "solver_is_native": info.solver_is_native,
        "solver_path": info.solver_path,
        "checker_engine": info.checker_engine,
        "checker_is_native": info.checker_is_native,
        "svg_engine": info.svg_engine,
        "svg_is_native": info.svg_is_native,
        "cpu_count": info.cpu_count,
    }


@app.get("/api/samples")
async def api_samples(
    q: Optional[str] = Query(default=None, description="Optional filename substring filter"),
    train_limit: int = Query(default=30, ge=5, le=200),
) -> Dict[str, Any]:
    items: List[Dict[str, Any]] = []
    train_total = 0
    q_low = q.strip().lower() if q else ""

    for prefix, group, directory in _sample_roots():
        files = sorted(directory.glob("*.json"))
        if prefix == "train":
            train_total = len(files)
            if q_low:
                files = [f for f in files if q_low in f.name.lower()]
            files = files[:train_limit]
        else:
            if q_low:
                files = [f for f in files if q_low in f.name.lower()]

        for path in files:
            if path.name == "manifest.json":
                continue
            try:
                items.append(_get_sample_meta(prefix, group, path))
            except Exception:
                continue

    return {
        "samples": items,
        "train_total": train_total,
    }


@app.get("/api/samples/{sample_id:path}")
async def api_get_sample(sample_id: str) -> Dict[str, Any]:
    path = _resolve_sample_path(sample_id)
    raw = _validate_input_schema(_read_sample_json(path))
    summary = summarize_input(raw)
    return {
        "sample_id": sample_id,
        "name": path.stem.replace("_", " "),
        "filename": path.name,
        "input_data": raw,
        "summary": summary,
    }


@app.post("/api/inspect-input")
async def api_inspect_input(
    request: Request,
    file: Optional[UploadFile] = File(default=None),
) -> Dict[str, Any]:
    filename = "custom_input.json"
    if file is not None:
        filename = file.filename or filename
        raw = await _read_upload_json(file, "uploaded file")
    else:
        body = await _read_body_json(request)
        raw = body.get("input_data", body)
        if body.get("filename"):
            filename = str(body["filename"])

    validated = _validate_input_schema(raw)
    summary = summarize_input(validated)
    return {
        "filename": filename,
        "input_data": validated,
        "summary": summary,
    }


async def _parse_solver_request(request: Request) -> Dict[str, Any]:
    content_type = request.headers.get("content-type", "")
    sample_id: Optional[str] = None
    label: str = "Custom Input"
    input_data: Optional[Dict[str, Any]] = None
    time_limit: float = 15.0
    threads: int = min(4, os.cpu_count() or 4)
    strategy: str = "auto"
    rotation_mode: str = "free"
    seed: int = 42

    if "multipart/form-data" in content_type:
        form = await request.form()
        upload = form.get("file")
        sample_id_val = form.get("sample_id")
        if sample_id_val:
            sample_id = str(sample_id_val)
            path = _resolve_sample_path(sample_id)
            input_data = _read_sample_json(path)
            label = path.name
        elif isinstance(upload, UploadFile):
            input_data = await _read_upload_json(upload, "uploaded file")
            label = upload.filename or "uploaded.json"
        if form.get("time_limit") is not None:
            time_limit = _as_finite_float("time_limit", str(form.get("time_limit")))
        if form.get("threads") is not None:
            threads = _as_int("threads", str(form.get("threads")))
        if form.get("strategy") is not None:
            strategy = str(form.get("strategy"))
        if form.get("rotation_mode") is not None:
            rotation_mode = str(form.get("rotation_mode"))
        if form.get("seed") is not None:
            seed = _as_int("seed", str(form.get("seed")))
    else:
        body = await _read_body_json(request)
        sample_id = body.get("sample_id")
        if sample_id and not body.get("input_data"):
            path = _resolve_sample_path(str(sample_id))
            input_data = _read_sample_json(path)
            label = body.get("label") or path.name
        elif body.get("input_data"):
            input_data = body["input_data"]
            label = body.get("label") or (str(sample_id) if sample_id else "Custom Input")
        time_limit = _as_finite_float("time_limit", body.get("time_limit", time_limit))
        threads = _as_int("threads", body.get("threads", threads))
        strategy = str(body.get("strategy", strategy))
        rotation_mode = str(body.get("rotation_mode", rotation_mode))
        seed = _as_int("seed", body.get("seed", seed))

    if input_data is None:
        raise HTTPException(status_code=400, detail="Provide either 'sample_id', 'input_data', or uploaded 'file'.")

    validated = _validate_input_schema(input_data)
    if seed < 0:
        raise HTTPException(status_code=400, detail="'seed' must be >= 0.")
    if strategy not in ("auto", "fast", "block", "gls"):
        strategy = "auto"
    if rotation_mode not in ("free", "ortho90"):
        rotation_mode = "free"
    max_limit = 115.0 if os.environ.get("VERCEL") else 300.0
    time_limit = max(2.0, min(max_limit, time_limit))
    max_threads = max(1, min(64, os.cpu_count() or 4)) if os.environ.get("VERCEL") else 64
    threads = max(1, min(max_threads, threads))

    return {
        "sample_id": sample_id,
        "label": label,
        "input_data": validated,
        "summary": summarize_input(validated),
        "time_limit": time_limit,
        "threads": threads,
        "strategy": strategy,
        "rotation_mode": rotation_mode,
        "seed": seed,
    }


def _terminate_process_cleanly(proc: Optional[subprocess.Popen[bytes]]) -> None:
    if proc is None:
        return
    if proc.poll() is None:
        try:
            proc.terminate()
        except OSError:
            pass
        try:
            proc.wait(timeout=1.5)
        except Exception:
            try:
                proc.kill()
            except OSError:
                pass
            try:
                proc.wait(timeout=1.0)
            except Exception:
                pass
    for pipe in (proc.stdout, proc.stderr):
        if pipe is not None:
            try:
                pipe.close()
            except Exception:
                pass


@app.post("/api/solve-stream")
async def api_solve_stream(request: Request) -> StreamingResponse:
    """
    Stateless single-request SSE solver stream.
    Works identically on local workstation AND stateless serverless/container hosts (Vercel),
    with isolated ephemeral temp dir cleanup and disconnect cancellation.
    """
    parsed = await _parse_solver_request(request)
    validated = parsed["input_data"]
    summary = parsed["summary"]
    job_id = uuid.uuid4().hex[:10]

    async def event_gen() -> AsyncGenerator[str, None]:
        started = time.monotonic()
        last_pos = 0
        last_out_mtime = 0.0
        last_pushed_n = -1
        last_keepalive = started
        latest_placements: List[Dict[str, Any]] = []
        last_layout_mtime = -1.0  # output.json mtime of the last layout event sent to the client
        proc: Optional[subprocess.Popen[bytes]] = None

        with tempfile.TemporaryDirectory(prefix=f"mf_{job_id}_", dir=str(RUNS_DIR)) as tmp_dir_str:
            run_dir = Path(tmp_dir_str)
            input_path = run_dir / "input.json"
            output_path = run_dir / "output.json"
            progress_path = run_dir / "progress.jsonl"
            input_path.write_text(json.dumps(validated, separators=(",", ":")), encoding="utf-8")

            try:
                proc, engine_name, is_native = launch_solver_subprocess(
                    input_path=input_path,
                    output_path=output_path,
                    progress_jsonl=progress_path,
                    time_limit=parsed["time_limit"],
                    threads=parsed["threads"],
                    seed=parsed["seed"],
                    strategy=parsed["strategy"],
                    rotation_mode=parsed["rotation_mode"],
                )

                meta_payload = {
                    "job_id": job_id,
                    "status": "running",
                    "engine": engine_name,
                    "engine_is_native": is_native,
                    "label": parsed["label"],
                    "strategy": parsed["strategy"],
                    "rotation_mode": parsed["rotation_mode"],
                    "time_limit": parsed["time_limit"],
                    "threads": parsed["threads"],
                    "seed": parsed["seed"],
                    "summary": summary,
                }
                yield f"event: meta\ndata: {json.dumps(meta_payload, separators=(',', ':'))}\n\n"

                while True:
                    if await request.is_disconnected():
                        await asyncio.to_thread(_terminate_process_cleanly, proc)
                        return

                    emitted = False

                    if progress_path.is_file():
                        new_records, last_pos = await asyncio.to_thread(
                            read_progress_jsonl_safe,
                            progress_path,
                            last_pos,
                        )
                        for rec in new_records:
                            emitted = True
                            yield f"event: progress\ndata: {json.dumps(rec, separators=(',', ':'))}\n\n"

                    if output_path.is_file():
                        try:
                            mtime = output_path.stat().st_mtime
                        except OSError:
                            mtime = 0.0
                        if mtime > last_out_mtime:
                            out_data = await asyncio.to_thread(read_output_json_safe, output_path)
                            if out_data is not None:
                                last_out_mtime = mtime
                                placements = out_data.get("placements", [])
                                set_ids = {pl.get("set_id") for pl in placements if isinstance(pl, dict)}
                                cur_n = len(set_ids)
                                if cur_n >= last_pushed_n and (
                                    cur_n > last_pushed_n or len(placements) > len(latest_placements)
                                ):
                                    last_pushed_n = cur_n
                                    latest_placements = placements
                                    used = cur_n * summary["set_area"]
                                    fabric_area = summary["fabric_area"]
                                    layout_snap = {
                                        "n": cur_n,
                                        "ts_ms": int((time.monotonic() - started) * 1000),
                                        "waste_area": round(max(0.0, fabric_area - used), 4),
                                        "utilization": round((used / fabric_area) if fabric_area > 0 else 0.0, 6),
                                        "placements": placements,
                                    }
                                    emitted = True
                                    last_layout_mtime = mtime
                                    yield f"event: layout\ndata: {json.dumps(layout_snap, separators=(',', ':'))}\n\n"

                    if proc.poll() is not None:
                        if progress_path.is_file():
                            final_records, last_pos = await asyncio.to_thread(
                                read_progress_jsonl_safe,
                                progress_path,
                                last_pos,
                                4,
                                0.02,
                                True,
                            )
                            for rec in final_records:
                                yield f"event: progress\ndata: {json.dumps(rec, separators=(',', ':'))}\n\n"
                        break

                    now = time.monotonic()
                    if emitted:
                        last_keepalive = now
                    elif now - last_keepalive >= 3.0:
                        last_keepalive = now
                        yield ": keepalive\n\n"

                    await asyncio.sleep(0.08)

                # The solver has exited, so output.json no longer changes.
                sent_count = len(latest_placements)
                try:
                    final_mtime = output_path.stat().st_mtime if output_path.is_file() else 0.0
                except OSError:
                    final_mtime = 0.0
                final_out = await asyncio.to_thread(read_output_json_safe, output_path)
                if final_out is not None:
                    latest_placements = final_out.get("placements", [])
                # Large layouts are several MB: do not send the same placements twice (layout + complete)
                placements_in_last_layout = (
                    final_out is not None
                    and final_mtime == last_layout_mtime
                    and len(latest_placements) == sent_count
                )

                check_res = await asyncio.to_thread(
                    run_check_solution,
                    validated,
                    {"placements": latest_placements},
                    parsed["rotation_mode"],
                )
                elapsed_ms = int((time.monotonic() - started) * 1000)

                status = "completed"
                error_message: Optional[str] = None
                rc = proc.returncode if proc else 0
                if rc != 0 and not latest_placements:
                    stderr_txt = ""
                    if proc and proc.stderr:
                        try:
                            stderr_txt = proc.stderr.read().decode("utf-8", errors="replace")[:500]
                        except Exception:
                            pass
                    status = "error"
                    error_message = f"Solver exited with code {rc}. {stderr_txt}".strip()

                done_payload = {
                    "job_id": job_id,
                    "status": status,
                    "elapsed_ms": elapsed_ms,
                    "engine": engine_name,
                    # null = identical to the placements of the last "layout" event
                    "placements": None if placements_in_last_layout else latest_placements,
                    "placements_in_last_layout": placements_in_last_layout,
                    "check_result": check_res,
                    "error_message": error_message,
                }
                yield f"event: complete\ndata: {json.dumps(done_payload, separators=(',', ':'))}\n\n"
            except asyncio.CancelledError:
                await asyncio.to_thread(_terminate_process_cleanly, proc)
                raise
            except Exception as exc:
                yield f"event: error\ndata: {json.dumps({'message': str(exc)})}\n\n"
            finally:
                await asyncio.to_thread(_terminate_process_cleanly, proc)

    return StreamingResponse(
        event_gen(),
        media_type="text/event-stream",
        headers={
            "Cache-Control": "no-cache, no-transform",
            "Connection": "keep-alive",
            "X-Accel-Buffering": "no",
        },
    )


@app.post("/api/jobs")
async def api_create_job(request: Request) -> Dict[str, Any]:
    parsed = await _parse_solver_request(request)
    sample_id = parsed["sample_id"]
    label = parsed["label"]
    validated = parsed["input_data"]
    summary = parsed["summary"]
    time_limit = parsed["time_limit"]
    threads = parsed["threads"]
    strategy = parsed["strategy"]
    rotation_mode = parsed["rotation_mode"]
    seed = parsed["seed"]

    job_id = uuid.uuid4().hex[:10]
    run_dir = RUNS_DIR / job_id
    run_dir.mkdir(parents=True, exist_ok=True)
    input_path = run_dir / "input.json"
    output_path = run_dir / "output.json"
    progress_path = run_dir / "progress.jsonl"
    input_path.write_text(json.dumps(validated, separators=(",", ":")), encoding="utf-8")

    proc, engine_name, is_native = launch_solver_subprocess(
        input_path=input_path,
        output_path=output_path,
        progress_jsonl=progress_path,
        time_limit=time_limit,
        threads=threads,
        seed=seed,
        strategy=strategy,
        rotation_mode=rotation_mode,
    )

    job = JobState(
        job_id=job_id,
        label=label,
        sample_id=sample_id,
        input_data=validated,
        summary=summary,
        time_limit=time_limit,
        threads=threads,
        strategy=strategy,
        rotation_mode=rotation_mode,
        seed=seed,
        engine=engine_name,
        engine_is_native=is_native,
        run_dir=run_dir,
        input_path=input_path,
        output_path=output_path,
        progress_path=progress_path,
        process=proc,
    )
    JOBS[job_id] = job
    _prune_finished_jobs()
    asyncio.create_task(_monitor_job(job))

    return {
        "job_id": job_id,
        "status": job.status,
        "engine": job.engine,
        "engine_is_native": job.engine_is_native,
        "label": job.label,
        "strategy": job.strategy,
        "rotation_mode": job.rotation_mode,
        "time_limit": job.time_limit,
        "threads": job.threads,
        "seed": job.seed,
        "summary": job.summary,
    }


@app.get("/api/jobs/{job_id}")
async def api_get_job(job_id: str) -> Dict[str, Any]:
    job = JOBS.get(job_id)
    if job is None:
        raise HTTPException(status_code=404, detail=f"Job '{job_id}' not found.")
    return {
        "job_id": job.job_id,
        "label": job.label,
        "sample_id": job.sample_id,
        "status": job.status,
        "engine": job.engine,
        "engine_is_native": job.engine_is_native,
        "strategy": job.strategy,
        "time_limit": job.time_limit,
        "threads": job.threads,
        "seed": job.seed,
        "elapsed_ms": job.elapsed_ms if job.status != "running" else int((time.monotonic() - job.started_monotonic) * 1000),
        "best_n": job.best_n,
        "summary": job.summary,
        "progress_events": job.progress_events,
        "placements": job.latest_placements,
        "check_result": job.check_result,
        "error_message": job.error_message,
    }


@app.get("/api/jobs/{job_id}/stream")
async def api_stream_job(job_id: str) -> StreamingResponse:
    job = JOBS.get(job_id)
    if job is None:
        raise HTTPException(status_code=404, detail=f"Job '{job_id}' not found.")

    queue: asyncio.Queue[Optional[Dict[str, Any]]] = asyncio.Queue(maxsize=256)
    job.subscribers.append(queue)

    async def event_gen() -> AsyncGenerator[str, None]:
        try:
            # Replay buffered progress & latest layout immediately for late joiners
            for rec in list(job.progress_events):
                yield f"event: progress\ndata: {json.dumps(rec)}\n\n"
            if job.latest_placements:
                used = job.best_n * job.summary["set_area"]
                fa = job.summary["fabric_area"]
                snap = {
                    "n": job.best_n,
                    "ts_ms": int((time.monotonic() - job.started_monotonic) * 1000),
                    "waste_area": round(max(0.0, fa - used), 4),
                    "utilization": round((used / fa) if fa > 0 else 0.0, 6),
                    "placements": job.latest_placements,
                }
                yield f"event: layout\ndata: {json.dumps(snap)}\n\n"

            if job.done_event.is_set():
                done_payload = {
                    "job_id": job.job_id,
                    "status": job.status,
                    "elapsed_ms": job.elapsed_ms,
                    "engine": job.engine,
                    "placements": job.latest_placements,
                    "check_result": job.check_result,
                    "error_message": job.error_message,
                }
                yield f"event: complete\ndata: {json.dumps(done_payload)}\n\n"
                return

            while True:
                try:
                    msg = await asyncio.wait_for(queue.get(), timeout=15.0)
                except asyncio.TimeoutError:
                    yield ": keepalive\n\n"
                    continue
                if msg is None:
                    break
                yield f"event: {msg['event']}\ndata: {json.dumps(msg['data'])}\n\n"
        finally:
            if queue in job.subscribers:
                job.subscribers.remove(queue)

    return StreamingResponse(
        event_gen(),
        media_type="text/event-stream",
        headers={
            "Cache-Control": "no-cache",
            "Connection": "keep-alive",
            "X-Accel-Buffering": "no",
        },
    )


@app.post("/api/jobs/{job_id}/stop")
async def api_stop_job(job_id: str) -> Dict[str, Any]:
    job = JOBS.get(job_id)
    if job is None:
        raise HTTPException(status_code=404, detail=f"Job '{job_id}' not found.")

    if job.status == "running":
        job.stop_requested = True
        proc = job.process
        if proc is not None and proc.poll() is None:
            try:
                proc.terminate()
            except OSError:
                pass
            # Wait briefly for clean flush, then force kill if stuck
            try:
                await asyncio.wait_for(asyncio.to_thread(proc.wait), timeout=1.5)
            except asyncio.TimeoutError:
                try:
                    proc.kill()
                except OSError:
                    pass
        try:
            await asyncio.wait_for(job.done_event.wait(), timeout=5.0)
        except asyncio.TimeoutError:
            pass

    return {
        "job_id": job.job_id,
        "status": job.status,
        "elapsed_ms": job.elapsed_ms,
        "placements": job.latest_placements,
        "check_result": job.check_result,
    }


@app.get("/api/jobs/{job_id}/export/json")
async def api_export_job_json(job_id: str) -> Response:
    job = JOBS.get(job_id)
    if job is None:
        raise HTTPException(status_code=404, detail=f"Job '{job_id}' not found.")
    clean = _sanitize_placements_for_export(job.input_data, job.latest_placements)
    payload = json.dumps({"placements": clean}, separators=(",", ":"))
    filename = f"markerflow_{job.job_id}_n{job.best_n}.json"
    return Response(
        content=payload,
        media_type="application/json",
        headers={"Content-Disposition": f'attachment; filename="{filename}"'},
    )


@app.get("/api/jobs/{job_id}/export/svg")
async def api_export_job_svg(job_id: str) -> Response:
    job = JOBS.get(job_id)
    if job is None:
        raise HTTPException(status_code=404, detail=f"Job '{job_id}' not found.")
    output_payload = {"placements": job.latest_placements}
    check_res = job.check_result
    if check_res is None and job.latest_placements:
        check_res = await asyncio.to_thread(run_check_solution, job.input_data, output_payload)
    svg_text = await asyncio.to_thread(run_export_svg, job.input_data, output_payload, check_res)
    filename = f"markerflow_{job.job_id}_n{job.best_n}.svg"
    return Response(
        content=svg_text,
        media_type="image/svg+xml",
        headers={"Content-Disposition": f'attachment; filename="{filename}"'},
    )


@app.post("/api/export/svg")
async def api_export_custom_svg(request: Request) -> Response:
    body = await _read_body_json(request)
    input_data = _validate_input_schema(body.get("input_data"))
    output_data = body.get("output_data") or {"placements": []}
    if not isinstance(output_data, dict) or not isinstance(output_data.get("placements", []), list):
        raise HTTPException(status_code=400, detail="'output_data' must be an object with a 'placements' list.")
    check_result = body.get("check_result")
    svg_text = await asyncio.to_thread(run_export_svg, input_data, output_data, check_result)
    return Response(
        content=svg_text,
        media_type="image/svg+xml",
        headers={"Content-Disposition": 'attachment; filename="markerflow_verified.svg"'},
    )


@app.post("/api/verify")
async def api_verify(
    request: Request,
    input_file: Optional[UploadFile] = File(default=None),
    output_file: Optional[UploadFile] = File(default=None),
    rotation_mode_form: Optional[str] = Form(default=None, alias="rotation_mode"),
) -> Dict[str, Any]:
    rotation_mode = "free"
    if input_file is not None and output_file is not None:
        input_data = await _read_upload_json(input_file, "input file")
        output_data = await _read_upload_json(output_file, "output file")
        # BUG-09: multipart uploads carry the rotation mode as a form field
        if rotation_mode_form in ("free", "ortho90"):
            rotation_mode = rotation_mode_form
    else:
        body = await _read_body_json(request)
        input_data = body.get("input_data")
        output_data = body.get("output_data")
        if body.get("rotation_mode") in ("free", "ortho90"):
            rotation_mode = str(body["rotation_mode"])

    validated_in = _validate_input_schema(input_data)
    if not isinstance(output_data, dict) or not isinstance(output_data.get("placements"), list):
        raise HTTPException(status_code=400, detail="Output JSON must contain a 'placements' list.")

    summary = summarize_input(validated_in)
    check_res = await asyncio.to_thread(run_check_solution, validated_in, output_data, rotation_mode)
    info = get_engine_info()

    return {
        "input_data": validated_in,
        "output_data": output_data,
        "summary": summary,
        "check_result": check_res,
        "checker_engine": info.checker_engine,
    }


@app.get("/api/verify/demo-broken")
async def api_verify_demo_broken() -> Dict[str, Any]:
    """
    Generate a deterministic intentionally flawed (input, output) pair for verifying
    the Exact Checker UI: includes an OVERLAP, a <1.0mm CLEARANCE_VIOLATION,
    and an OUT_OF_BOUNDS polygon.
    """
    sample_path = SAMPLES_DIR / "02_circles_and_concave.json"
    input_data = json.loads(sample_path.read_text(encoding="utf-8"))
    piece_map = {p["id"]: p for p in input_data["pieces"]}

    def shift_poly(pid: str, dx: float, dy: float) -> List[List[float]]:
        return [[round(x + dx, 3), round(y + dy, 3)] for x, y in piece_map[pid]["vertices"]]

    # Build Set 1 with intentional overlap + clearance < 1mm + out-of-bounds
    placements: List[Dict[str, Any]] = [
        # Valid base placements
        {"set_id": 1, "piece_id": "C_YOKE", "vertices": shift_poly("C_YOKE", 20, 20)},
        # Intentional OVERLAP: L_BRACKET overlaps right edge of C_YOKE
        {"set_id": 1, "piece_id": "L_BRACKET", "vertices": shift_poly("L_BRACKET", 220, 40)},
        {"set_id": 1, "piece_id": "C_YOKE", "vertices": shift_poly("C_YOKE", 540, 20)},
        {"set_id": 1, "piece_id": "L_BRACKET", "vertices": shift_poly("L_BRACKET", 840, 20)},
        {"set_id": 1, "piece_id": "CHEVRON_WING", "vertices": shift_poly("CHEVRON_WING", 20, 340)},
        # Intentional OUT_OF_BOUNDS: extends beyond L = 3200
        {"set_id": 1, "piece_id": "CHEVRON_WING", "vertices": shift_poly("CHEVRON_WING", 3040, 1180)},
        {"set_id": 1, "piece_id": "T_GUSSET", "vertices": shift_poly("T_GUSSET", 320, 340)},
        # Intentional CLEARANCE_VIOLATION (0.45 mm < 1.0 mm) between CIRCLE_LARGE (R=135) and CIRCLE_MED (R=82)
        # Center distance = 135 + 82 + 0.45 = 217.45 mm
        {"set_id": 1, "piece_id": "CIRCLE_LARGE", "center": [1250.0, 200.0]},
        {"set_id": 1, "piece_id": "CIRCLE_MED", "center": [1467.45, 200.0]},
        {"set_id": 1, "piece_id": "CIRCLE_MED", "center": [1720.0, 200.0]},
        {"set_id": 1, "piece_id": "CIRCLE_SMALL", "center": [1900.0, 120.0]},
        {"set_id": 1, "piece_id": "CIRCLE_SMALL", "center": [2020.0, 120.0]},
        {"set_id": 1, "piece_id": "CIRCLE_SMALL", "center": [2140.0, 120.0]},
    ]
    output_data = {"placements": placements}
    summary = summarize_input(input_data)
    check_res = await asyncio.to_thread(run_check_solution, input_data, output_data)
    info = get_engine_info()

    return {
        "input_data": input_data,
        "output_data": output_data,
        "summary": summary,
        "check_result": check_res,
        "checker_engine": info.checker_engine,
    }


# ---------------------------------------------------------------------------
# Static Offline Frontend Hosting (web/frontend/dist)
# ---------------------------------------------------------------------------

if (FRONTEND_DIST / "assets").is_dir():
    app.mount("/assets", StaticFiles(directory=str(FRONTEND_DIST / "assets")), name="assets")


@app.get("/{full_path:path}")
async def serve_spa(full_path: str) -> Response:
    if full_path.startswith("api/"):
        return JSONResponse({"detail": "Not found"}, status_code=404)
    if FRONTEND_DIST.is_dir():
        candidate = (FRONTEND_DIST / full_path).resolve()
        # BUG-17: real path containment check (startswith() also matches a sibling "dist_x" folder)
        if full_path and candidate.is_file() and candidate.is_relative_to(FRONTEND_DIST.resolve()):
            return FileResponse(candidate)
        index_html = FRONTEND_DIST / "index.html"
        if index_html.is_file():
            return FileResponse(index_html)
    return JSONResponse(
        {
            "app": "MarkerFlow Studio API",
            "status": "Frontend not built yet. Run `npm run build` in web/frontend/.",
        },
        status_code=200,
    )


if __name__ == "__main__":
    import uvicorn

    is_vercel = bool(os.environ.get("VERCEL"))
    port = int(os.environ.get("PORT", "80" if is_vercel else "8000"))
    host = os.environ.get("HOST", "0.0.0.0" if is_vercel else "127.0.0.1")
    print(f"MarkerFlow Studio starting at http://{host}:{port}")
    uvicorn.run(app, host=host, port=port, log_level="info")
