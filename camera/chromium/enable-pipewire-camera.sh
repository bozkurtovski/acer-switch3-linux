#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Enable Chromium's PipeWire camera/portal backend on Fedora.
# Without this Chromium enumerates every /dev/video* V4L2 node, exposing the
# raw IPU4 capture nodes instead of the two libcamera cameras.
set -euo pipefail

CONF="/etc/chromium/chromium.conf"

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

if [ ! -f "$CONF" ]; then
    echo "Chromium config not found: $CONF" >&2
    exit 1
fi

if grep -q 'WebRtcPipeWireCamera' "$CONF" && \
   grep -q 'disable-gpu-memory-buffer-video-frames' "$CONF"; then
    echo "Chromium PipeWire camera settings are already present in $CONF."
    exit 0
fi

cp -a "$CONF" "$CONF.bak-$(date +%Y%m%d-%H%M%S)"
if ! grep -q 'WebRtcPipeWireCamera' "$CONF"; then
    if grep -q '^ENABLE_FEATURES="AllowQt"' "$CONF"; then
        sed -i 's/^ENABLE_FEATURES="AllowQt"/ENABLE_FEATURES="AllowQt,WebRtcPipeWireCamera"/' "$CONF"
    else
        printf '\n# Added by acer-switch3-linux: use PipeWire/portal cameras\nENABLE_FEATURES="${ENABLE_FEATURES:+$ENABLE_FEATURES,}WebRtcPipeWireCamera"\n' >> "$CONF"
    fi
fi
if ! grep -q 'disable-gpu-memory-buffer-video-frames' "$CONF"; then
    sed -i 's/AcceleratedVideoDecodeLinuxGL,AcceleratedVideoDecodeLinuxZeroCopyGL/AcceleratedVideoDecodeLinuxGL/' "$CONF" || true
    printf '\n# Added by acer-switch3-linux: avoid Apollo Lake GBM/VAAPI video corruption\nCHROMIUM_FLAGS+=" --disable-gpu-memory-buffer-video-frames --disable-accelerated-video-encode"\n' >> "$CONF"
fi

echo "Enabled Chromium PipeWire camera and stable video paths in $CONF. Fully restart Chromium."
