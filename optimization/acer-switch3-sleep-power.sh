#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Disable non-essential wake sources before sleep on the Acer Switch 3 so
# the USB controllers and HID battery/touch devices can power down during S3.
# Lid switch (PNP0C0D) and power button (PNP0C0C) remain wake-capable.
set -u

write_disabled() {
    [ -e "$1" ] || return 0
    echo disabled > "$1" 2>/dev/null || true
}

# USB controllers (xHCI + its PCIe root port) and attached USB devices.
for dev in 0000:00:14.0 0000:00:15.0; do
    write_disabled "/sys/bus/pci/devices/$dev/power/wakeup"
done
for dev in /sys/bus/usb/devices/*; do
    write_disabled "$dev/power/wakeup"
done

# Elan HID battery/stylus and AC-adapter wake sources are not needed to wake
# from the lid switch or power button.
for w in /sys/class/wakeup/wakeup*; do
    [ -e "$w/name" ] || continue
    name=$(cat "$w/name" 2>/dev/null || true)
    case "$name" in
        *battery*|ADP1)
            write_disabled "$w/device/power/wakeup"
            ;;
    esac
done

# ACPI wake toggles: RP02 (xHCI root port) and XHC (xHCI controller).
acpi_disable() {
    local name="$1"
    awk -v n="$name" '$1 == n && $3 ~ /^\*enabled/ { found = 1 }
        END { exit !found }' /proc/acpi/wakeup 2>/dev/null || return 0
    echo "$name" > /proc/acpi/wakeup 2>/dev/null || true
}
acpi_disable RP02
acpi_disable XHC

exit 0
