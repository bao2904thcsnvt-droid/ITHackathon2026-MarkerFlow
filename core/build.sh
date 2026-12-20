#!/usr/bin/env bash
set -euo pipefail

CORE_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${CORE_DIR}/.." && pwd)"
BUILD_DIR="${REPO_ROOT}/build"
mkdir -p "${BUILD_DIR}"

USE_CMAKE=0
BUILD_TESTS=0
for arg in "$@"; do
  case "$arg" in
    --cmake) USE_CMAKE=1 ;;
    --tests) BUILD_TESTS=1 ;;
  esac
done

START_SEC=$(date +%s)

if [[ "${USE_CMAKE}" -eq 1 ]]; then
  cmake -S "${CORE_DIR}" -B "${BUILD_DIR}/cmake_obj" -DCMAKE_BUILD_TYPE=Release
  cmake --build "${BUILD_DIR}/cmake_obj" --target solver -j
  if [[ "${BUILD_TESTS}" -eq 1 ]]; then
    cmake --build "${BUILD_DIR}/cmake_obj" --target test_core -j
  fi
else
  SOURCES=(
    "${CORE_DIR}/src/core/json_io.cpp"
    "${CORE_DIR}/src/geometry/polygon.cpp"
    "${CORE_DIR}/src/geometry/decomposition.cpp"
    "${CORE_DIR}/src/geometry/piece.cpp"
    "${CORE_DIR}/src/geometry/collision.cpp"
    "${CORE_DIR}/src/geometry/verifier.cpp"
    "${CORE_DIR}/src/strategies/constructive.cpp"
    "${CORE_DIR}/src/strategies/block_tiling.cpp"
    "${CORE_DIR}/src/strategies/gls_optimizer.cpp"
    "${CORE_DIR}/src/strategies/solver_engine.cpp"
  )
  FLAGS=(-O3 -std=c++20 -fopenmp -Wall -Wextra "-I${CORE_DIR}/include")
  echo "[build.sh] Compiling ${BUILD_DIR}/solver ..."
  g++ "${FLAGS[@]}" "${SOURCES[@]}" "${CORE_DIR}/src/main.cpp" -o "${BUILD_DIR}/solver"
  if [[ "${BUILD_TESTS}" -eq 1 ]]; then
    echo "[build.sh] Compiling ${BUILD_DIR}/test_core ..."
    g++ "${FLAGS[@]}" "${SOURCES[@]}" "${CORE_DIR}/tests/test_core.cpp" -o "${BUILD_DIR}/test_core"
  fi
fi

END_SEC=$(date +%s)
echo "[build.sh] Build succeeded in $((END_SEC - START_SEC))s -> ${BUILD_DIR}/solver"
