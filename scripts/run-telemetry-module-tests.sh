#!/usr/bin/env bash
# Build and run core.telemetry tests (telemetry + session + math object libs).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT}/build-telemetry"
export CXX="${CXX:-g++}"

echo "[run-telemetry-module-tests] CMAKE_BINARY_DIR=${BUILD_DIR}"

cmake -S "${ROOT}" -B "${BUILD_DIR}" -G Ninja \
  -DBUILD_TESTS=ON \
  -DCOREENGINE_TELEMETRY_STANDALONE=ON

cmake --build "${BUILD_DIR}" --target coreengine_telemetry_tests
ctest --test-dir "${BUILD_DIR}" --output-on-failure
