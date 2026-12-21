#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Unload the Acer Switch 3 IPU4 camera stack before system sleep.
# Runs as root from acer-camera-suspend.service (Before=sleep.target), so the
# user session is still thawed and WirePlumber can be stopped cleanly.
set -u

LOG_TAG="acer-camera-suspend"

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

# Stop the on-demand virtual camera feeder first so its GStreamer producers
# and the libcamera camera stream exit before the modules are unloaded.
as_user timeout 8 systemctl --user stop acer-virtual-camera-manager.service \
    >/dev/null 2>&1 || true

# WirePlumber keeps /dev/media0 and the IPU4 video nodes open; stop it while
# the user session is still thawed. acer-camera-load.sh starts it again after
# resume.
as_user timeout 8 systemctl --user stop wireplumber.service \
    >/dev/null 2>&1 || true
for _ in 1 2 3 4 5 6 7 8 9 10; do
    if ! as_user systemctl --user is-active --quiet wireplumber.service \
        >/dev/null 2>&1; then
        break
    fi
    sleep 0.5
done

# Unbind the ACPI i2c sensor clients first so the sensor modules can unload.
for pair in "gc2355 i2c-GCSN2355:00" "gc5005 i2c-GCSN5005:00"; do
    set -- $pair
    drv=$1
    dev=$2
    [ -e "/sys/bus/i2c/drivers/$drv/$dev" ] && \
        echo "$dev" > "/sys/bus/i2c/drivers/$drv/unbind" 2>/dev/null || true
done

remaining=""
for _ in 1 2 3 4 5; do
    remaining=""
    for m in gc2355 gc5005 intel_ipu4_isys intel_ipu4 ambu_ipu_bridge; do
        if lsmod | grep -q "^$m "; then
            modprobe -r "$m" >/dev/null 2>&1 || \
                rmmod "$m" >/dev/null 2>&1 || remaining="$remaining $m"
        fi
    done
    [ -z "$remaining" ] && break
    sleep 1
done

if [ -n "$remaining" ]; then
    log "warning: could not unload:$remaining"
else
    log "IPU4 camera stack unloaded before sleep"
fi

# Skip the bmc150 accelerometer's failing resume path; acer-camera-resume.sh
# rebinds the i2c client after resume so it is reprobed cleanly.
if [ -e /sys/bus/i2c/drivers/bmc150_accel_i2c/i2c-BOSC0200:00 ]; then
    echo "i2c-BOSC0200:00" > \
        /sys/bus/i2c/drivers/bmc150_accel_i2c/unbind 2>/dev/null || true
fi

exit 0
