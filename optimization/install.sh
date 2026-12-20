#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Install Acer Switch 3 zram and eMMC-friendly sysctl tuning.
set -euo pipefail

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

HERE="$(cd "$(dirname "$0")" && pwd)"

install -m 644 "$HERE/zram-generator.conf" /etc/systemd/zram-generator.conf
install -m 644 "$HERE/99-acer-switch3-zram.conf" \
    /etc/sysctl.d/99-acer-switch3-zram.conf
sysctl --system >/dev/null

echo "Acer Switch 3 zram/sysctl tuning installed."
echo "The zram-generator config takes effect on the next boot;"
echo "the existing zram0 already uses lzo-rle with ram-sized swap."
