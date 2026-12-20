#!/usr/bin/env bash
set -euo pipefail

PORT="${PORT:-8000}"
WEB_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$WEB_DIR/.." && pwd)"
FRONTEND_DIR="$WEB_DIR/frontend"
DIST_DIR="$FRONTEND_DIR/dist"

if [ -x "$WEB_DIR/.venv/bin/python" ]; then
  PYTHON_BIN="$WEB_DIR/.venv/bin/python"
elif [ -x "$REPO_ROOT/.venv_wsl/bin/python" ]; then
  PYTHON_BIN="$REPO_ROOT/.venv_wsl/bin/python"
elif command -v python3 >/dev/null 2>&1; then
  PYTHON_BIN="$(command -v python3)"
else
  PYTHON_BIN="$(command -v python)"
fi

echo "[MarkerFlow Studio] Using Python: $PYTHON_BIN"

if ! "$PYTHON_BIN" -c "import fastapi, uvicorn, numpy" >/dev/null 2>&1; then
  echo "[MarkerFlow Studio] Installing backend dependencies..."
  "$PYTHON_BIN" -m pip install -r "$WEB_DIR/backend/requirements.txt"
fi

if [ ! -f "$DIST_DIR/index.html" ] || [ "${1:-}" = "--rebuild" ]; then
  echo "[MarkerFlow Studio] Building offline frontend bundle..."
  (cd "$FRONTEND_DIR" && ([ -d node_modules ] || npm install) && npm run build)
fi

echo "[MarkerFlow Studio] Starting 100% offline server at http://localhost:$PORT"
cd "$REPO_ROOT"
PORT="$PORT" exec "$PYTHON_BIN" "$WEB_DIR/backend/main.py"
