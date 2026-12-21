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
install -m 644 "$HERE/99-acer-switch3-emmc.rules" \
    /etc/udev/rules.d/99-acer-switch3-emmc.rules
install -d /etc/systemd/journald.conf.d
install -m 644 "$HERE/99-acer-switch3-journald.conf" \
    /etc/systemd/journald.conf.d/99-acer-switch3-journald.conf
sysctl --system >/dev/null
udevadm control --reload-rules || true
for d in /sys/block/mmcblk[0-9]; do
    [ -e "$d/queue/scheduler" ] || continue
    echo mq-deadline > "$d/queue/scheduler" 2>/dev/null || true
    echo 256 > "$d/queue/read_ahead_kb" 2>/dev/null || true
done
install -m 755 "$HERE/acer-switch3-sleep-power.sh" \
    /usr/local/sbin/acer-switch3-sleep-power.sh
install -m 644 "$HERE/acer-switch3-sleep-power.service" \
    /etc/systemd/system/acer-switch3-sleep-power.service
systemctl daemon-reload
systemctl enable acer-switch3-sleep-power.service
systemctl restart systemd-journald || true
journalctl --vacuum-size=50M >/dev/null 2>&1 || true

echo "Acer Switch 3 zram/sysctl/eMMC/journald tuning installed."
echo "The zram-generator config takes effect on the next boot;"
echo "the existing zram0 already uses lzo-rle with ram-sized swap."
echo "Use 'noatime' in /etc/fstab for root/home/boot (see README.md)."
echo "Printer services are intentionally not installed/enabled by this script."
echo "Disable them with:"
echo "  sudo systemctl disable --now cups.path cups.socket cups.service cups-browsed.service"
