#!/usr/bin/env bash
# Installs FabCAD into rm-appload (xovi) on a reMarkable Paper Pro so it appears
# as a native launcher tile inside stock xochitl without manual SSH commands.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${ROOT_DIR}/build-ferrari}"
HOST="${REMARKABLE_HOST:-root@10.11.99.1}"
APPLOAD_DIR="/home/root/xovi/exthome/appload/fabcad"

if [[ ! -f "${BUILD_DIR}/fabcad" ]]; then
    echo "Cross-compiled binary not found at ${BUILD_DIR}/fabcad — building first..."
    "${ROOT_DIR}/deploy.sh" --build-only
fi

echo "==> Installing FabCAD binary and AppLoad manifest on ${HOST}"
ssh "${HOST}" "mkdir -p /home/root/fabcad/projects /home/root/fabcad/exports ${APPLOAD_DIR}"
scp "${BUILD_DIR}/fabcad" "${BUILD_DIR}/fabcad-evdev-probe" "${HOST}:/home/root/fabcad/"
scp "${ROOT_DIR}/appload/launch-appload.sh" "${HOST}:/home/root/fabcad/launch-appload.sh"
scp "${ROOT_DIR}/appload/manifest.json" "${HOST}:${APPLOAD_DIR}/manifest.json"
ssh "${HOST}" "chmod +x /home/root/fabcad/fabcad /home/root/fabcad/fabcad-evdev-probe /home/root/fabcad/launch-appload.sh"

echo "==> Restarting xochitl via xovi/start so AppLoad registers FabCAD"
ssh "${HOST}" "if [ -x /home/root/xovi/start ]; then /home/root/xovi/start; else systemctl restart xochitl; fi"
echo "==> Done! Open the AppLoad drawer in xochitl to launch FabCAD."
