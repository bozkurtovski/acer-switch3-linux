#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the Acer Switch 3 dock-aware KWin on-screen keyboard service.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

HERE="$(cd "$(dirname "$0")" && pwd)"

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
UID_NUM="$(id -u "$USER_NAME")"
USER_HOME="$(getent passwd "$USER_NAME" | cut -d: -f6)"

install -m 755 "$HERE/acer-switch3-dock-mode.py" \
    /usr/local/bin/acer-switch3-dock-mode.py
install -d -o "$UID_NUM" -g "$UID_NUM" "$USER_HOME/.config/systemd/user"
install -m 644 -o "$UID_NUM" -g "$UID_NUM" \
    "$HERE/systemd/acer-switch3-dock-mode.service" \
    "$USER_HOME/.config/systemd/user/acer-switch3-dock-mode.service"

if runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        systemctl --user daemon-reload >/dev/null 2>&1; then
    runuser -u "$USER_NAME" -- env \
        XDG_RUNTIME_DIR="/run/user/$UID_NUM" \
        DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$UID_NUM/bus" \
        systemctl --user enable --now --no-block acer-switch3-dock-mode.service
else
    install -d -o "$UID_NUM" -g "$UID_NUM" \
        "$USER_HOME/.config/systemd/user/default.target.wants"
    ln -sf ../acer-switch3-dock-mode.service \
        "$USER_HOME/.config/systemd/user/default.target.wants/acer-switch3-dock-mode.service"
    chown -h "$UID_NUM:$UID_NUM" \
        "$USER_HOME/.config/systemd/user/default.target.wants/acer-switch3-dock-mode.service"
fi

echo "Dock-aware on-screen keyboard service installed for $USER_NAME."
