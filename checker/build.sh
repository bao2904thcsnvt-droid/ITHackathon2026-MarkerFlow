#!/usr/bin/env bash
# Direct g++ C++20 build script for Linux / macOS
# Produces: <repo_root>/build/checker_bin

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
OUT_BIN="${BUILD_DIR}/checker_bin"

mkdir -p "${BUILD_DIR}"

CXX="${CXX:-g++}"
EXTRA_FLAGS=()
if [[ "$(uname -s)" == "Linux" ]]; then
  EXTRA_FLAGS+=(-static-libgcc -static-libstdc++)
fi

echo "Building ${OUT_BIN} with ${CXX} ..."
"${CXX}" -O3 -std=c++20 -Wall -Wextra -Wpedantic "${EXTRA_FLAGS[@]}" \
  -I "${SCRIPT_DIR}/cpp" \
  "${SCRIPT_DIR}/cpp/main.cpp" \
  -o "${OUT_BIN}"

echo "Built successfully: ${OUT_BIN}"
