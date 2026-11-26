#!/bin/sh
# Wrapper invoked by AppLoad (xovi) or qtfb-shim on the reMarkable Paper Pro.
export FABCAD_HOME="/home/root/fabcad"
mkdir -p "${FABCAD_HOME}/projects" "${FABCAD_HOME}/exports"

# When launched under AppLoad / qtfb, keep the injected platform; when launched
# standalone without a display server, default to the hardware epaper plugin.
if [ -z "${QT_QPA_PLATFORM:-}" ]; then
    export QT_QPA_PLATFORM=epaper
fi

exec /home/root/fabcad/fabcad "$@"
