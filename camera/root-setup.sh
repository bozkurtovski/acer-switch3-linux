#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# One-time root setup for Acer Switch 3 camera bring-up on Fedora.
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

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this script with sudo." >&2
    exit 1
fi

dnf install -y --setopt=install_weak_deps=False \
    gcc make binutils glibc-devel "kernel-devel-${KVER}" \
    acpica-tools v4l-utils dkms pciutils usbutils

mkdir -p "$WORKDIR/acpi" "$WORKDIR/logs"

# Dump and decompile all ACPI tables for camera power/GPIO/SSDB analysis.
if command -v acpidump >/dev/null; then
    acpidump -o "$WORKDIR/acpi/acpidump.dat" || true
fi
if [ -f "$WORKDIR/acpi/acpidump.dat" ]; then
    acpixtract -a "$WORKDIR/acpi/acpidump.dat" -d "$WORKDIR/acpi" >/dev/null 2>&1 || true
fi
for f in "$WORKDIR"/acpi/*.dat; do
    [ -e "$f" ] || continue
    iasl -d "$f" >/dev/null 2>&1 || true
done

# Collect useful hardware state.
{
    echo "== uname =="; uname -a
    echo "== lspci =="; lspci -nnk
    echo "== i2c devices =="; ls -l /sys/bus/i2c/devices/
    echo "== ACPI camera devices =="; ls -l /sys/bus/acpi/devices/ | grep -E 'GCSN|INT3472' || true
    echo "== acpi driver links =="
    for d in /sys/bus/acpi/devices/INT3472:* /sys/bus/acpi/devices/GCSN*; do
        echo "-- $d"; ls -l "$d/driver" 2>&1 || true
        cat "$d/modalias" "$d/status" "$d/path" 2>/dev/null || true
    done
    echo "== dmesg camera =="; dmesg | grep -Ei 'ipu|GCSN|INT3472|camera|5a88' || true
} > "$WORKDIR/logs/hardware-before.log" 2>&1

chown -R "${USER_NAME}:${USER_NAME}" "$WORKDIR/acpi" "$WORKDIR/logs"
chmod -R u+rwX,go+rX "$WORKDIR/acpi" "$WORKDIR/logs"

echo "Root setup complete. ACPI tables and hardware log are in $WORKDIR"
