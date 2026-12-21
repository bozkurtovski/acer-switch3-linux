#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the Acer Switch 3 IPU4 camera stack persistently:
#  - firmware, kernel modules, modprobe blacklist
#  - boot-time load service/timer
#  - WirePlumber config and user refresh service
#
# Run with sudo after building the modules into the build directory
# (default: ~/acer-cam-build, override with ACER_CAM_BUILD_DIR).
set -euo pipefail

WORKDIR="$(cd "$(dirname "$0")" && pwd)"
KVER="$(uname -r)"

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
if [ -z "$USER_NAME" ]; then
    echo "Could not determine the desktop user; set ACER_CAMERA_USER." >&2
    exit 1
fi
USER_HOME="$(getent passwd "$USER_NAME" | cut -d: -f6)"
UID_NUM="$(id -u "$USER_NAME")"
BUILD="${ACER_CAM_BUILD_DIR:-$USER_HOME/acer-cam-build}"

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

# Firmware: the original Acer Windows CPD image understood by the legacy ABI.
FW_SRC="$WORKDIR/firmware/ipu4_cpd_b0.bin"
FW_SHA="e9a9b2085adc18dd23cbabb2be701a5fff0ded465a9dbb5469e91ecc9dbad262"
if [ ! -f "$FW_SRC" ]; then
    echo "Missing firmware: $FW_SRC" >&2
    echo "The Acer firmware binary is not redistributed with this repository;" >&2
    echo "see firmware/README.md for how to obtain it and verify its checksum." >&2
    exit 1
fi
if [ "$(sha256sum "$FW_SRC" | awk '{print $1}')" != "$FW_SHA" ]; then
    echo "Firmware checksum mismatch: $FW_SRC" >&2
    exit 1
fi
install -m 644 "$FW_SRC" /lib/firmware/ipu4_cpd_b0.bin

# Kernel modules.
MODDIR="/lib/modules/$KVER/extra/acer-camera"
install -d "$MODDIR"
for f in \
    "$BUILD/ipu4/ambu-ipu-bridge.ko" \
    "$BUILD/ipu4/intel-ipu4.ko" \
    "$BUILD/ipu4/intel-ipu4-isys.ko" \
    "$BUILD/drivers/gc2355.ko" \
    "$BUILD/drivers/gc5005.ko"; do
    if [ ! -f "$f" ]; then
        echo "Missing module: $f" >&2
        exit 1
    fi
    install -m 644 "$f" "$MODDIR/"
done
depmod -a "$KVER"

# Prevent udev from loading the modules before the delayed service.
install -m 644 "$WORKDIR/modprobe-acer-camera.conf" /etc/modprobe.d/acer-camera.conf

# Boot-time loader.
install -m 755 "$WORKDIR/acer-camera-load.sh" /usr/local/sbin/acer-camera-load.sh
install -m 644 "$WORKDIR/systemd/acer-camera-load.service" /etc/systemd/system/acer-camera-load.service
install -m 644 "$WORKDIR/systemd/acer-camera-load.timer" /etc/systemd/system/acer-camera-load.timer
# Sleep handling: unload the IPU4 camera stack before suspend and reload it
# after resume, avoiding the broken IPU4 system-resume path.
install -m 755 "$WORKDIR/acer-camera-suspend.sh" /usr/local/sbin/acer-camera-suspend.sh
install -m 755 "$WORKDIR/acer-camera-resume.sh" /usr/local/sbin/acer-camera-resume.sh
install -m 644 "$WORKDIR/systemd/acer-camera-suspend.service" /etc/systemd/system/acer-camera-suspend.service
install -m 644 "$WORKDIR/systemd/acer-camera-resume.service" /etc/systemd/system/acer-camera-resume.service
install -d /usr/lib/systemd/system-sleep
install -m 755 "$WORKDIR/systemd/acer-camera-sleep-hook.sh" /usr/lib/systemd/system-sleep/acer-camera
systemctl daemon-reload
systemctl enable acer-camera-load.timer acer-camera-suspend.service

# libcamera simple-IPA tuning for the two GalaxyCore sensors (CCM etc.).
# Also shipped in the custom libcamera RPM; installing here keeps the
# tuning active even if libcamera is updated/reinstalled.
install -d /usr/share/libcamera/ipa/simple
install -m 644 "$WORKDIR/libcamera/tuning/gc2355.yaml" \
    "$WORKDIR/libcamera/tuning/gc5005.yaml" \
    /usr/share/libcamera/ipa/simple/

# WirePlumber: hide raw V4L2 nodes; expose libcamera cameras only.
install -d /etc/wireplumber/wireplumber.conf.d
install -m 644 "$WORKDIR/wireplumber/50-acer-ipu4.conf" \
    /etc/wireplumber/wireplumber.conf.d/50-acer-ipu4.conf

# GStreamer/Kamoso: hide the raw IPU4 nodes from v4l2deviceprovider so
# DeviceMonitor only offers the libcamera/PipeWire camera nodes.
# Also override 60-persistent-v4l.rules to skip v4l_id on IPU4 nodes;
# probing those nodes causes firmware close/reset timeouts.
install -d /etc/udev/rules.d
install -m 644 "$WORKDIR/udev/60-persistent-v4l.rules" \
    /etc/udev/rules.d/60-persistent-v4l.rules
install -m 644 "$WORKDIR/udev/99-acer-ipu4-hide-v4l.rules" \
    /etc/udev/rules.d/99-acer-ipu4-hide-v4l.rules
install -m 644 "$WORKDIR/udev/99-acer-v4l2loopback.rules" \
    /etc/udev/rules.d/99-acer-v4l2loopback.rules

# Plasma camera indicator: show the tray icon only while a camera is in use.
# The stock applet also shows an icon while cameras are merely idle.
install -m 755 "$WORKDIR/plasma-cameraindicator/org.kde.plasma.cameraindicator.so" \
    /usr/lib64/qt6/plugins/plasma/applets/org.kde.plasma.cameraindicator.so

# Virtual V4L2 cameras for Zoom and other V4L2-only applications.
install -m 644 "$WORKDIR/modprobe-v4l2loopback-acer.conf" \
    /etc/modprobe.d/acer-v4l2loopback.conf
install -m 644 "$WORKDIR/modules-load-v4l2loopback.conf" \
    /etc/modules-load.d/acer-v4l2loopback.conf
modprobe v4l2loopback 2>/dev/null || true
udevadm control --reload-rules || true
udevadm trigger --subsystem-match=video4linux || true

# User-level WirePlumber refresh and virtual camera services.
install -d -o "$UID_NUM" -g "$UID_NUM" "$USER_HOME/.config/systemd/user"
install -m 644 -o "$UID_NUM" -g "$UID_NUM" \
    "$WORKDIR/systemd/camera-wireplumber-refresh.service" \
    "$USER_HOME/.config/systemd/user/camera-wireplumber-refresh.service"
# Stop/remove the old always-on feed units if present.
runuser -u "$USER_NAME" -- env \
    XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
    DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
    systemctl --user disable --now 'acer-virtual-camera@front.service' \
    'acer-virtual-camera@back.service' >/dev/null 2>&1 || true
rm -f "$USER_HOME/.config/systemd/user/acer-virtual-camera@.service"
rm -f /usr/local/bin/acer-virtual-camera-feed.sh

install -m 755 "$WORKDIR/virtual-camera-manager.py" \
    /usr/local/bin/acer-virtual-camera-manager.py
install -m 644 -o "$UID_NUM" -g "$UID_NUM" \
    "$WORKDIR/systemd/acer-virtual-camera-manager.service" \
    "$USER_HOME/.config/systemd/user/acer-virtual-camera-manager.service"

if runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        systemctl --user daemon-reload >/dev/null 2>&1; then
    runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        systemctl --user enable --now --no-block camera-wireplumber-refresh.service
    runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        systemctl --user enable --now --no-block \
        acer-virtual-camera-manager.service
else
    install -d -o "$UID_NUM" -g "$UID_NUM" \
        "$USER_HOME/.config/systemd/user/default.target.wants"
    ln -sf ../camera-wireplumber-refresh.service \
        "$USER_HOME/.config/systemd/user/default.target.wants/camera-wireplumber-refresh.service"
    chown -h "$UID_NUM:$UID_NUM" \
        "$USER_HOME/.config/systemd/user/default.target.wants/camera-wireplumber-refresh.service"
    ln -sf ../acer-virtual-camera-manager.service \
        "$USER_HOME/.config/systemd/user/default.target.wants/acer-virtual-camera-manager.service"
    chown -h "$UID_NUM:$UID_NUM" \
        "$USER_HOME/.config/systemd/user/default.target.wants/acer-virtual-camera-manager.service"
fi

echo "Persistent camera setup installed for kernel $KVER."
