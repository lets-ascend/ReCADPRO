#!/usr/bin/env bash
# Cross-compiles FabCAD with the official reMarkable Paper Pro (ferrari) Yocto
# SDK, deploys it to root@10.11.99.1:/home/root/fabcad/, installs fabcad.service,
# stops xochitl, and launches FabCAD against the hardware epaper QPA backend.
#
# Works directly on BOTH:
#   - macOS (Apple Silicon / Intel): automatically cross-compiles inside the
#     persistent OrbStack/Docker volume set up by ./scripts/setup-paperpro-mac.sh
#   - Linux (x86_64 / aarch64): sources the local SDK directly
#
# Usage:
#   ./deploy.sh                       # build + deploy + launch on 10.11.99.1
#   ./deploy.sh --build-only          # cross-compile only (no SSH)
#   ./deploy.sh --no-launch           # deploy binaries + systemd unit, don't start
#   REMARKABLE_HOST=root@192.168.1.42 ./deploy.sh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build-ferrari}"
HOST="${REMARKABLE_HOST:-root@10.11.99.1}"
REMOTE_DIR="/home/root/fabcad"
SDK_VOL="fabcad-ferrari-sdk-vol"
SDK_META_FILE="${ROOT_DIR}/.sdk-platform"
BUILD_ONLY=0
LAUNCH=1

for arg in "$@"; do
    case "$arg" in
        --build-only) BUILD_ONLY=1 ;;
        --no-launch)  LAUNCH=0 ;;
        *) echo "Unknown argument: $arg" >&2; exit 2 ;;
    esac
done

# ---------------------------------------------------------------------------
# 1. Cross-compile Release aarch64 Paper Pro binaries
# ---------------------------------------------------------------------------
if [[ "$(uname -s)" == "Darwin" ]]; then
    if ! command -v docker >/dev/null 2>&1; then
        echo "Error: Docker / OrbStack is required on macOS to run the Linux Yocto SDK." >&2
        exit 1
    fi
    if ! docker volume inspect "${SDK_VOL}" >/dev/null 2>&1; then
        echo "Error: Paper Pro SDK volume '${SDK_VOL}' is not initialized yet." >&2
        echo "Run ./scripts/setup-paperpro-mac.sh first!" >&2
        exit 1
    fi

    PLATFORM="linux/arm64"
    IMAGE_TAG="fabcad-ferrari-sdk:arm64"
    if [[ -f "${SDK_META_FILE}" ]]; then
        IFS='|' read -r PLATFORM IMAGE_TAG < "${SDK_META_FILE}"
    fi

    if ! docker image inspect "${IMAGE_TAG}" >/dev/null 2>&1; then
        echo "==> Building SDK container image (${IMAGE_TAG})..."
        docker build --platform "${PLATFORM}" -t "${IMAGE_TAG}" \
            -f "${ROOT_DIR}/scripts/Dockerfile.sdk" "${ROOT_DIR}/scripts"
    fi

    REL_BUILD_DIR="build-ferrari"
    echo "==> Cross-compiling FabCAD for Paper Pro (aarch64) via ${IMAGE_TAG}..."
    docker run --rm --platform "${PLATFORM}" \
        -v "${SDK_VOL}:/opt/remarkable-sdk:ro" \
        -v "${ROOT_DIR}:/work" \
        -w /work \
        "${IMAGE_TAG}" \
        bash -lc "
            set -euo pipefail
            ENV_SCRIPT=\$(ls /opt/remarkable-sdk/environment-setup-*remarkable-linux 2>/dev/null | head -n1)
            if [[ -z \"\$ENV_SCRIPT\" ]]; then
                echo 'Error: SDK volume is empty. Re-run ./scripts/setup-paperpro-mac.sh' >&2
                exit 1
            fi
            source \"\$ENV_SCRIPT\"
            cmake -S /work -B '/work/${REL_BUILD_DIR}' -G Ninja \
                -DCMAKE_BUILD_TYPE=Release \
                -DFAB_DEVICE=ON \
                -DFAB_BUILD_TESTS=OFF
            cmake --build '/work/${REL_BUILD_DIR}' --target fabcad fabcad-evdev-probe -j\$(nproc)
        "
    BUILD_DIR="${ROOT_DIR}/${REL_BUILD_DIR}"
else
    if [[ -z "${OECORE_TARGET_SYSROOT:-}" ]]; then
        CANDIDATES=()
        [[ -n "${SDK_ENV:-}" ]] && CANDIDATES+=("$SDK_ENV")
        for p in \
            /opt/codex/ferrari/*/environment-setup-cortexa53-crypto-remarkable-linux \
            /opt/codex/ferrari/*/environment-setup-aarch64-remarkable-linux \
            /opt/remarkable-sdk/environment-setup-*remarkable-linux \
            "$HOME"/remarkable-sdk/*/environment-setup-*remarkable-linux \
            "$HOME"/remarkable-sdk/environment-setup-*remarkable-linux; do
            [[ -f "$p" ]] && CANDIDATES+=("$p")
        done
        if [[ ${#CANDIDATES[@]} -eq 0 ]]; then
            echo "Error: reMarkable Paper Pro (ferrari) SDK environment not found." >&2
            echo "Install the ferrari toolchain from https://developer.remarkable.com" >&2
            echo "or set SDK_ENV=/path/to/environment-setup-..." >&2
            exit 1
        fi
        echo "==> Sourcing SDK: ${CANDIDATES[0]}"
        # shellcheck disable=SC1090
        source "${CANDIDATES[0]}"
    fi

    echo "==> Configuring FabCAD (Release, aarch64 Paper Pro) in ${BUILD_DIR}"
    cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" \
        -DCMAKE_BUILD_TYPE=Release \
        -DFAB_DEVICE=ON \
        -DFAB_BUILD_TESTS=OFF

    JOBS="$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 4)"
    echo "==> Building fabcad and fabcad-evdev-probe (-j${JOBS})"
    cmake --build "${BUILD_DIR}" --target fabcad fabcad-evdev-probe -j "${JOBS}"
fi

if [[ "$BUILD_ONLY" -eq 1 ]]; then
    echo "==> Build complete: ${BUILD_DIR}/fabcad"
    exit 0
fi

# ---------------------------------------------------------------------------
# 2. Deploy to /home/root/fabcad/ over SSH/SCP + install systemd service
# ---------------------------------------------------------------------------
echo "==> Preparing ${HOST}:${REMOTE_DIR}"
ssh "${HOST}" "mkdir -p ${REMOTE_DIR}/projects ${REMOTE_DIR}/exports"

echo "==> Stopping xochitl so FabCAD owns the Gallery 3 display"
ssh "${HOST}" "systemctl stop xochitl || true"

echo "==> Copying binaries and systemd unit via scp"
scp "${BUILD_DIR}/fabcad" "${BUILD_DIR}/fabcad-evdev-probe" \
    "${ROOT_DIR}/appload/launch-appload.sh" "${HOST}:${REMOTE_DIR}/"
scp "${ROOT_DIR}/appload/fabcad.service" "${HOST}:/etc/systemd/system/fabcad.service"
ssh "${HOST}" "chmod +x ${REMOTE_DIR}/fabcad ${REMOTE_DIR}/fabcad-evdev-probe ${REMOTE_DIR}/launch-appload.sh && systemctl daemon-reload"

if [[ "$LAUNCH" -eq 0 ]]; then
    echo "==> Deployed to ${HOST}:${REMOTE_DIR}/fabcad (run 'ssh ${HOST} systemctl start fabcad' anytime)."
    exit 0
fi

# ---------------------------------------------------------------------------
# 3. Launch with the epaper QPA platform plugin; restore xochitl on exit
# ---------------------------------------------------------------------------
echo "==> Launching FabCAD on ${HOST} (Ctrl+C to quit and restart xochitl)"
trap 'echo "==> Restarting xochitl..."; ssh "${HOST}" "systemctl start xochitl || true"' EXIT INT TERM
ssh -t "${HOST}" "QT_QPA_PLATFORM=epaper FABCAD_HOME=${REMOTE_DIR} ${REMOTE_DIR}/fabcad"
