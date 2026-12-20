#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Load the Acer Switch 3 IPU4 camera driver stack in the required order.
# Installed as /usr/local/sbin/acer-camera-load.sh and run by
# acer-camera-load.service after the boot CSE settle delay.
set -u

KVER="$(uname -r)"
LOG_TAG="acer-camera-load"

detect_user() {
    if [ -n "${ACER_CAMERA_USER:-}" ]; then
        echo "$ACER_CAMERA_USER"
    elif [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
        echo "$SUDO_USER"
    else
        getent passwd | awk -F: '$3 >= 1000 && $3 < 60000 && $7 !~ /(nologin|false)$/ { print $1; exit }'
    fi
}

USER_NAME="$(detect_user)"
UID_NUM="$(id -u "$USER_NAME" 2>/dev/null || true)"

log() {
    echo "$LOG_TAG: $*"
}

as_user() {
    [ -n "$UID_NUM" ] || return 0
    [ -S "/run/user/$UID_NUM/bus" ] || return 0
    runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        "$@" 2>/dev/null || true
}

cleanup_stack() {
    # WirePlumber keeps the IPU4 media/video nodes open; let it go first so
    # the modules can actually be unloaded during a retry or resume reload.
    as_user systemctl --user stop wireplumber.service
    sleep 1
    # Unbind the ACPI i2c clients first so the sensor modules can unload.
    [ -e /sys/bus/i2c/drivers/gc2355/unbind ] && \
        echo "i2c-GCSN2355:00" > /sys/bus/i2c/drivers/gc2355/unbind 2>/dev/null || true
    [ -e /sys/bus/i2c/drivers/gc5005/unbind ] && \
        echo "i2c-GCSN5005:00" > /sys/bus/i2c/drivers/gc5005/unbind 2>/dev/null || true
    for m in gc2355 gc5005 intel_ipu4_isys intel_ipu4 ambu_ipu_bridge; do
        rmmod "$m" 2>/dev/null || true
    done
    sleep 1
}

load_stack() {
    for m in ipu_bridge videodev mc v4l2-async v4l2-fwnode videobuf2-v4l2 \
             videobuf2-dma-sg videobuf2-common v4l2-cci \
             intel_skl_int3472_discrete intel_skl_int3472_common; do
        modprobe "$m" >/dev/null 2>&1 || true
    done
    modprobe ambu_ipu_bridge || return 1
    modprobe intel_ipu4 || return 1
    sleep 2
    modprobe intel_ipu4_isys || return 1
    sleep 2
    modprobe gc2355 || return 1
    modprobe gc5005 || return 1
    sleep 1
    # A sensor module that was still loaded when its i2c client was unbound
    # makes modprobe a no-op; bind the client explicitly in that case.
    for pair in "gc2355 i2c-GCSN2355:00" "gc5005 i2c-GCSN5005:00"; do
        set -- $pair
        drv=$1; dev=$2
        if [ -e "/sys/bus/i2c/devices/$dev" ] && \
           [ ! -e "/sys/bus/i2c/devices/$dev/driver" ] && \
           [ -e "/sys/bus/i2c/drivers/$drv/bind" ]; then
            echo "$dev" > "/sys/bus/i2c/drivers/$drv/bind" 2>/dev/null || true
        fi
    done
    sleep 1
    [ -e /dev/media0 ]
}

# Safe to run repeatedly: do nothing when the full stack is already present.
stack_loaded() {
    [ -e /dev/media0 ] || return 1
    [ -e /sys/bus/i2c/drivers/gc2355/i2c-GCSN2355:00 ] || return 1
    [ -e /sys/bus/i2c/drivers/gc5005/i2c-GCSN5005:00 ] || return 1
    lsmod | grep -q '^intel_ipu4_isys ' || return 1
    return 0
}

if stack_loaded; then
    log "already loaded"
    exit 0
fi

# If a previous attempt left a partial stack, start clean.
cleanup_stack

for attempt in $(seq 1 8); do
    if load_stack; then
        log "loaded on attempt $attempt"
        # Probe/enumerate the new media device once the user session is up.
        as_user systemctl --user start wireplumber.service
        exit 0
    fi
    log "attempt $attempt failed; retrying in 8s"
    cleanup_stack
    sleep 8
done

log "failed to load IPU4 camera stack after 8 attempts"
exit 1
