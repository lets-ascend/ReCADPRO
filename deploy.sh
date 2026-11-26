#!/usr/bin/env bash
# Cross-compiles FabCAD with the official reMarkable Paper Pro (ferrari) Yocto
# SDK, deploys it to root@10.11.99.1:/home/root/fabcad/, stops xochitl, and
# launches it against the hardware epaper QPA backend.
#
# Usage:
#   ./deploy.sh                       # build + deploy + launch on 10.11.99.1
#   ./deploy.sh --build-only          # cross-compile only (no SSH)
#   REMARKABLE_HOST=192.168.1.42 ./deploy.sh
#   SDK_ENV=/opt/codex/ferrari/.../environment-setup-cortexa53-crypto-remarkable-linux ./deploy.sh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build-ferrari}"
HOST="${REMARKABLE_HOST:-root@10.11.99.1}"
REMOTE_DIR="/home/root/fabcad"
BUILD_ONLY=0
LAUNCH=1

for arg in "$@"; do
    case "$arg" in
        --build-only) BUILD_ONLY=1 ;;
        --no-launch)  LAUNCH=0 ;;
        *) echo "Unknown argument: $arg" >&2; exit 2 ;;
    esac
done

# 1. Source the reMarkable Codex Yocto SDK environment if not already active.
if [[ -z "${OECORE_TARGET_SYSROOT:-}" ]]; then
    CANDIDATES=()
    [[ -n "${SDK_ENV:-}" ]] && CANDIDATES+=("$SDK_ENV")
    for p in \
        /opt/codex/ferrari/*/environment-setup-cortexa53-crypto-remarkable-linux \
        /opt/codex/ferrari/*/environment-setup-aarch64-remarkable-linux \
        "$HOME"/remarkable-sdk/*/environment-setup-*remarkable-linux \
        "$HOME"/remarkable-sdk/environment-setup-*remarkable-linux; do
        [[ -f "$p" ]] && CANDIDATES+=("$p")
    done
    if [[ ${#CANDIDATES[@]} -eq 0 ]]; then
        echo "Error: reMarkable Paper Pro (ferrari) SDK environment not found." >&2
        echo "Install the ferrari toolchain from https://developer.remarkable.com" >&2
        echo "or set SDK_ENV=/path/to/environment-setup-cortexa53-crypto-remarkable-linux" >&2
        exit 1
    fi
    echo "==> Sourcing SDK: ${CANDIDATES[0]}"
    # shellcheck disable=SC1090
    source "${CANDIDATES[0]}"
fi

# 2. Configure & build Release aarch64 binary.
echo "==> Configuring FabCAD (Release, aarch64 Paper Pro) in ${BUILD_DIR}"
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
    -DCMAKE_BUILD_TYPE=Release \
    -DFAB_DEVICE=ON \
    -DFAB_BUILD_TESTS=OFF

JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null || echo 4)"
echo "==> Building fabcad and fabcad-evdev-probe (-j${JOBS})"
cmake --build "${BUILD_DIR}" --target fabcad fabcad-evdev-probe -j "${JOBS}"

if [[ "$BUILD_ONLY" -eq 1 ]]; then
    echo "==> Build complete: ${BUILD_DIR}/fabcad"
    exit 0
fi

# 3. Deploy to /home/root/fabcad/ over SSH/SCP.
echo "==> Preparing ${HOST}:${REMOTE_DIR}"
ssh "${HOST}" "mkdir -p ${REMOTE_DIR}/projects ${REMOTE_DIR}/exports"

echo "==> Stopping xochitl so FabCAD owns the Gallery 3 display"
ssh "${HOST}" "systemctl stop xochitl || true"

echo "==> Copying binaries via scp"
scp "${BUILD_DIR}/fabcad" "${BUILD_DIR}/fabcad-evdev-probe" "${HOST}:${REMOTE_DIR}/"
ssh "${HOST}" "chmod +x ${REMOTE_DIR}/fabcad ${REMOTE_DIR}/fabcad-evdev-probe"

if [[ "$LAUNCH" -eq 0 ]]; then
    echo "==> Deployed to ${HOST}:${REMOTE_DIR}/fabcad (xochitl stopped; --no-launch set)."
    exit 0
fi

# 4. Launch with the epaper QPA platform plugin; restore xochitl on exit.
echo "==> Launching FabCAD on ${HOST} (Ctrl+C to quit and restart xochitl)"
trap 'echo "==> Restarting xochitl..."; ssh "${HOST}" "systemctl start xochitl || true"' EXIT INT TERM
ssh -t "${HOST}" "QT_QPA_PLATFORM=epaper FABCAD_HOME=${REMOTE_DIR} ${REMOTE_DIR}/fabcad"
