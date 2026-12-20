#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install the Acer Switch 3 accelerometer hwdb fix (screen auto-rotation).
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

HERE="$(cd "$(dirname "$0")" && pwd)"
install -d /etc/udev/hwdb.d
install -m 644 "$HERE/udev/61-sensor-local.hwdb" \
    /etc/udev/hwdb.d/61-sensor-local.hwdb

systemd-hwdb update
udevadm trigger --action=change --sysname-match=iio:device0 || true
systemctl try-restart iio-sensor-proxy.service >/dev/null 2>&1 || true

echo "Installed Acer Switch 3 accelerometer hwdb fix (board name 'Tahiti')."
