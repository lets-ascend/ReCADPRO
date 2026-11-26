#!/usr/bin/env bash
# Turnkey macOS -> reMarkable Paper Pro (ferrari) setup script.
#
# What it sets up for you:
#   1. Probes your Paper Pro over USB-C (10.11.99.1) or Wi-Fi ($REMARKABLE_HOST),
#      prints its exact OS version so you grab the matching ferrari SDK, and
#      installs your ~/.ssh/id_ed25519.pub key for passwordless deploy.
#   2. Imports the downloaded `remarkable-production-image-*-ferrari-public-*-toolchain.sh`
#      from ~/Downloads (or --sdk <file>) into a native ext4 Docker volume
#      (`fabcad-ferrari-sdk-vol`), avoiding macOS case-insensitive APFS issues.
#
# Usage:
#   ./scripts/setup-paperpro-mac.sh
#   ./scripts/setup-paperpro-mac.sh --sdk ~/Downloads/remarkable-production-image-*-ferrari-public-aarch64-toolchain.sh
#   REMARKABLE_HOST=root@192.168.1.50 ./scripts/setup-paperpro-mac.sh
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST="${REMARKABLE_HOST:-root@10.11.99.1}"
SDK_VOL="fabcad-ferrari-sdk-vol"
SDK_META_FILE="${ROOT_DIR}/.sdk-platform"
SDK_INSTALLER=""
SKIP_SSH=0

while [[ $# -gt 0 ]]; do
    case "$1" in
        --sdk)      SDK_INSTALLER="$2"; shift 2 ;;
        --skip-ssh) SKIP_SSH=1; shift ;;
        *) echo "Unknown option: $1" >&2; exit 2 ;;
    esac
done

echo "=================================================================="
echo "  FabCAD — reMarkable Paper Pro (ferrari) Setup for macOS"
echo "=================================================================="

# ---------------------------------------------------------------------------
# 1. Check Paper Pro connection & SSH key pairing
# ---------------------------------------------------------------------------
HOST_IP="${HOST#*@}"
if [[ "$SKIP_SSH" -eq 0 ]]; then
    echo ""
    echo "[1/2] Checking Paper Pro connection at ${HOST}..."
    if ping -c 1 -t 2 "${HOST_IP}" >/dev/null 2>&1; then
        echo "  ✓ Paper Pro reachable at ${HOST_IP}!"
        if ! ssh -o BatchMode=yes -o ConnectTimeout=4 "${HOST}" 'true' 2>/dev/null; then
            PUB_KEY=""
            for k in "$HOME/.ssh/id_ed25519.pub" "$HOME/.ssh/id_rsa.pub"; do
                [[ -f "$k" ]] && PUB_KEY="$k" && break
            done
            if [[ -z "$PUB_KEY" ]]; then
                echo "  Generating ~/.ssh/id_ed25519 SSH key..."
                ssh-keygen -t ed25519 -N "" -f "$HOME/.ssh/id_ed25519"
                PUB_KEY="$HOME/.ssh/id_ed25519.pub"
            fi
            echo "  Copying SSH public key (${PUB_KEY}) to ${HOST}."
            echo "  (Enter the root password shown on Paper Pro: Settings -> General -> Help -> Copyrights and licenses)"
            ssh-copy-id -i "${PUB_KEY}" "${HOST}"
        else
            echo "  ✓ Passwordless SSH already working!"
        fi

        echo "  Querying Paper Pro OS version..."
        ssh -o ConnectTimeout=5 "${HOST}" '
            echo -n "  Device Arch : "; uname -m
            if [ -f /etc/os-release ]; then
                . /etc/os-release
                echo "  OS Image    : ${PRETTY_NAME:-unknown} (${IMG_VERSION:-})"
            fi
            grep -E "REMARKABLE_RELEASE_VERSION|RELEASE_VERSION" /usr/share/remarkable/update.conf /etc/version 2>/dev/null | sed "s/^/  Firmware    : /" || true
        '
    else
        echo "  ! Paper Pro not detected at ${HOST_IP} right now."
        echo "    Plug in your Paper Pro via USB-C (Developer Mode enabled) or pass REMARKABLE_HOST=root@<wifi-ip>"
        echo "    and re-run this script anytime to pair SSH keys."
    fi
fi

# ---------------------------------------------------------------------------
# 2. Import the official ferrari Yocto SDK into an ext4 Docker volume
# ---------------------------------------------------------------------------
echo ""
echo "[2/2] Checking reMarkable Paper Pro (ferrari) Yocto SDK..."

if [[ -z "$SDK_INSTALLER" ]]; then
    for candidate in \
        "$HOME"/Downloads/remarkable-production-image-*ferrari*toolchain*.sh \
        "${ROOT_DIR}"/remarkable-sdk/*ferrari*toolchain*.sh \
        "${ROOT_DIR}"/*ferrari*toolchain*.sh; do
        if [[ -f "$candidate" ]]; then
            SDK_INSTALLER="$candidate"
            break
        fi
    done
fi

if [[ -z "$SDK_INSTALLER" ]]; then
    # Check if already installed in Docker volume
    if docker volume inspect "${SDK_VOL}" >/dev/null 2>&1; then
        EXISTING_ENV="$(docker run --rm -v "${SDK_VOL}:/opt/remarkable-sdk:ro" debian:trixie \
            sh -c 'ls /opt/remarkable-sdk/environment-setup-*remarkable-linux 2>/dev/null | head -n1' || true)"
        if [[ -n "$EXISTING_ENV" ]]; then
            echo "  ✓ SDK already installed in Docker volume '${SDK_VOL}' (${EXISTING_ENV})!"
            echo "  You are ready to build & deploy with: ./deploy.sh"
            exit 0
        fi
    fi

    echo "  ! No ferrari SDK installer found in ~/Downloads yet."
    echo ""
    echo "  To complete cross-compiler setup:"
    echo "    1. Open https://developer.remarkable.com/documentation/sdk"
    echo "    2. Download the Paper Pro ('ferrari') toolchain matching your tablet's OS version."
    echo "       -> Prefer the 'aarch64' host installer (OS 3.27+) for full native Apple Silicon speed!"
    echo "          (e.g. remarkable-production-image-*-ferrari-public-aarch64-toolchain.sh)"
    echo "    3. Leave it in ~/Downloads and re-run:"
    echo "         ./scripts/setup-paperpro-mac.sh"
    exit 0
fi

SDK_BASENAME="$(basename "$SDK_INSTALLER")"
SDK_DIRNAME="$(cd "$(dirname "$SDK_INSTALLER")" && pwd)"

if [[ "$SDK_BASENAME" == *"aarch64-toolchain"* ]]; then
    PLATFORM="linux/arm64"
    IMAGE_TAG="fabcad-ferrari-sdk:arm64"
elif [[ "$SDK_BASENAME" == *"x86_64-toolchain"* ]]; then
    PLATFORM="linux/amd64"
    IMAGE_TAG="fabcad-ferrari-sdk:amd64"
else
    PLATFORM="linux/arm64"
    IMAGE_TAG="fabcad-ferrari-sdk:arm64"
fi

echo "  Found installer : ${SDK_INSTALLER}"
echo "  Container arch  : ${PLATFORM} (${IMAGE_TAG})"

echo "  Building SDK runner container image..."
docker build --platform "${PLATFORM}" -t "${IMAGE_TAG}" -f "${ROOT_DIR}/scripts/Dockerfile.sdk" "${ROOT_DIR}/scripts"

echo "  Extracting SDK into persistent ext4 Docker volume '${SDK_VOL}' (one-time step, ~1-3 mins)..."
docker volume create "${SDK_VOL}" >/dev/null
docker run --rm --platform "${PLATFORM}" \
    -v "${SDK_VOL}:/opt/remarkable-sdk" \
    -v "${SDK_DIRNAME}:/installer:ro" \
    "${IMAGE_TAG}" \
    bash -lc "rm -rf /opt/remarkable-sdk/* && chmod +x '/installer/${SDK_BASENAME}' || true; sh '/installer/${SDK_BASENAME}' -d /opt/remarkable-sdk -y && ls -la /opt/remarkable-sdk/environment-setup-*"

printf '%s|%s\n' "${PLATFORM}" "${IMAGE_TAG}" > "${SDK_META_FILE}"

echo ""
echo "=================================================================="
echo "  ✓ SDK Installed Successfully!"
echo "  Build & deploy to your Paper Pro anytime with:"
echo "    ./deploy.sh"
echo "=================================================================="
