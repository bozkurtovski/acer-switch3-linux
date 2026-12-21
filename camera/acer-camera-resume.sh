#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Restore the Acer Switch 3 IPU4 camera stack after suspend/hibernate.
# Runs as root from acer-camera-resume.service.
set -u

LOG_TAG="acer-camera-resume"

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
        "$@"
}

stack_loaded() {
    [ -e /dev/media0 ] || return 1
    [ -e /sys/bus/i2c/drivers/gc2355/i2c-GCSN2355:00 ] || return 1
    [ -e /sys/bus/i2c/drivers/gc5005/i2c-GCSN5005:00 ] || return 1
    lsmod | grep -q '^intel_ipu4_isys ' || return 1
    return 0
}

# Give PCI/ACPI and the user session a moment to settle after resume.
sleep 2

if ! stack_loaded; then
    log "camera stack missing after resume; reloading"
    as_user systemctl --user stop wireplumber.service 2>/dev/null || true
    if ! /usr/local/sbin/acer-camera-load.sh; then
        log "camera stack reload failed"
        exit 1
    fi
fi

# Rebind the accelerometer that was unbound before suspend so it is
# reprobed cleanly instead of running its failing resume callback.
if [ -e /sys/bus/i2c/devices/i2c-BOSC0200:00 ] && \
   [ ! -e /sys/bus/i2c/devices/i2c-BOSC0200:00/driver ] && \
   [ -e /sys/bus/i2c/drivers/bmc150_accel_i2c/bind ]; then
    echo "i2c-BOSC0200:00" > \
        /sys/bus/i2c/drivers/bmc150_accel_i2c/bind 2>/dev/null || true
fi

# Restart the on-demand virtual camera feeder (its GStreamer producers may
# have been interrupted by suspend) and refresh WirePlumber's camera list.
as_user systemctl --user restart --no-block \
    acer-virtual-camera-manager.service 2>/dev/null || true
as_user systemctl --user start --no-block \
    camera-wireplumber-refresh.service 2>/dev/null || true

log "camera resume handling started"
exit 0
