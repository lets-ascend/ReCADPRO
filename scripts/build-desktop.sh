#!/usr/bin/env bash
# Native desktop build & test script (macOS Homebrew Qt 6 or Linux system Qt 6).
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build}"
PREFIX_ARGS=()

if [[ -z "${CMAKE_PREFIX_PATH:-}" && -d "/opt/homebrew/opt/qt" ]]; then
    PREFIX_ARGS+=("-DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt")
fi

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${CMAKE_BUILD_TYPE:-RelWithDebInfo}" \
    -DFAB_BUILD_TESTS=ON \
    "${PREFIX_ARGS[@]}"

cmake --build "${BUILD_DIR}"
ctest --test-dir "${BUILD_DIR}" --output-on-failure
echo "==> Desktop binary ready: ${BUILD_DIR}/fabcad"
