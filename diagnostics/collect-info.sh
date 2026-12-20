#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Collect Acer Switch 3 (SW312-31) Linux diagnostics for bug reports.
# Prints hardware/driver status without SSID, MAC address or hostname.
set -u

usage() {
    cat <<'EOF'
Usage: collect-info.sh [-o OUTPUT_FILE]

Collects Acer Switch 3 hardware/driver diagnostics into a text file.
Run as root (sudo) for complete input/libinput and kernel log details.

Options:
  -o, --output FILE   Write to FILE (default: acer-switch3-info-<date>.txt)
  -h, --help          Show this help
EOF
}

OUT=""
while [ $# -gt 0 ]; do
    case "$1" in
        -o|--output)
            [ $# -ge 2 ] || { usage >&2; exit 2; }
            OUT="$2"
            shift 2
            ;;
        -h|--help)
            usage
            exit 0
            ;;
        *)
            echo "Unknown option: $1" >&2
            usage >&2
            exit 2
            ;;
    esac
done

stamp="$(date +%Y%m%d-%H%M%S)"
if [ -z "$OUT" ]; then
    if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
        user_home="$(getent passwd "$SUDO_USER" | cut -d: -f6)"
        OUT="${user_home:-$PWD}/acer-switch3-info-$stamp.txt"
    else
        OUT="$PWD/acer-switch3-info-$stamp.txt"
    fi
fi

exec > >(tee "$OUT") 2>&1

section() {
    printf '\n===== %s =====\n' "$*"
}

run() {
    printf '\n$ %s\n' "$*"
    "$@" 2>&1 || true
}

run_root() {
    if [ "$(id -u)" -eq 0 ]; then
        printf '\n$ %s\n' "$*"
        "$@" 2>&1 || true
    elif sudo -n true 2>/dev/null; then
        printf '\n$ sudo -n %s\n' "$*"
        sudo -n "$@" 2>&1 || true
    else
        printf '\n[skip root-only command: %s]\n' "$*"
    fi
}

printf 'Acer Switch 3 diagnostics - %s\n' "$(date -Is)"
printf 'Output file: %s\n' "$(basename "$OUT")"

run_desktop_systemctl() {
    if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
        local uid_num
        uid_num="$(id -u "$SUDO_USER" 2>/dev/null || true)"
        if [ -n "$uid_num" ] && [ -S "/run/user/$uid_num/bus" ]; then
            printf '\n$ systemctl --user %s\n' "$*"
            sudo -u "$SUDO_USER" env XDG_RUNTIME_DIR="/run/user/$uid_num" \
                DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$uid_num/bus" \
                systemctl --user "$@" 2>&1 || true
            return
        fi
    fi
    run systemctl --user "$@"
}

run_desktop() {
    if [ "$(id -u)" -eq 0 ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
        local uid_num
        uid_num="$(id -u "$SUDO_USER" 2>/dev/null || true)"
        if [ -n "$uid_num" ] && [ -S "/run/user/$uid_num/bus" ]; then
            sudo -u "$SUDO_USER" env XDG_RUNTIME_DIR="/run/user/$uid_num" \
                DBUS_SESSION_BUS_ADDRESS="unix:path=/run/user/$uid_num/bus" \
                "$@" 2>&1 || true
            return
        fi
    fi
    "$@" 2>&1 || true
}

section "System and DMI"
run uname -srm
if [ -r /etc/os-release ]; then
    run grep -E '^(NAME|VERSION|PRETTY_NAME)=' /etc/os-release
fi
for f in sys_vendor product_name product_version board_vendor board_name \
         bios_version bios_date; do
    [ -r "/sys/class/dmi/id/$f" ] && printf '%-18s %s\n' "$f:" "$(cat "/sys/class/dmi/id/$f")"
done
[ -r /proc/cmdline ] && printf '%-18s %s\n' "kernel cmdline:" "$(cat /proc/cmdline)"

section "Acer Switch 3 project files"
for f in /etc/udev/hwdb.d/61-sensor-local.hwdb \
         /etc/udev/rules.d/60-persistent-v4l.rules \
         /etc/udev/rules.d/99-acer-ipu4-hide-v4l.rules \
         /etc/wireplumber/wireplumber.conf.d/50-acer-ipu4.conf \
         /etc/systemd/system/acer-camera-load.service \
         /etc/systemd/system/acer-camera-load.timer \
         /usr/local/sbin/acer-camera-load.sh; do
    if [ -e "$f" ]; then printf 'present: %s\n' "$f"; else printf 'missing: %s\n' "$f"; fi
done
run rpm -q upower upower-libs libcamera libcamera-ipa libcamera-tools kamoso 2>/dev/null

section "Accelerometer / auto-rotation"
run systemctl is-active iio-sensor-proxy.service
for d in /sys/bus/iio/devices/iio:device*; do
    [ -e "$d/name" ] || continue
    printf '\n%s: %s\n' "$d" "$(cat "$d/name" 2>/dev/null)"
    for a in in_accel_x_raw in_accel_y_raw in_accel_z_raw in_accel_scale buffer/enable; do
        [ -e "$d/$a" ] && printf '  %-20s %s\n' "$a:" "$(cat "$d/$a" 2>/dev/null)"
    done
done
run systemd-hwdb query 'sensor:modalias:acpi:BOSC0200:*:dmi:*:svnAcer:*:rnTahiti:*'
run systemd-hwdb query 'sensor:modalias:acpi:BOSC0200:*:dmi:*:svnAcer:*:rnTahiti_S:*'

section "Power, batteries and thermal"
run upower -e
printf '\nUPower battery devices:\n'
for d in /sys/class/power_supply/*; do
    [ -d "$d" ] || continue
    printf '  %s: type=%s present=%s scope=%s capacity=%s\n' \
        "$(basename "$d")" \
        "$(cat "$d/type" 2>/dev/null)" \
        "$(cat "$d/present" 2>/dev/null || echo n/a)" \
        "$(cat "$d/scope" 2>/dev/null || echo n/a)" \
        "$(cat "$d/capacity" 2>/dev/null || echo n/a)"
done
if upower -e 2>/dev/null | grep -q 'battery_BAT0'; then
    printf '\nBAT0 summary:\n'
    upower -i /org/freedesktop/UPower/devices/battery_BAT0 2>/dev/null | \
        grep -E 'native-path|state|warning-level|energy:|energy-full:|energy-full-design:|energy-rate:|percentage:|capacity:' | head -12
fi
printf '\nStylus HID battery entries in UPower:\n'
if upower -e 2>/dev/null | grep -q 'battery_hid'; then
    echo "  present (phantom battery likely not hidden)"
else
    echo "  none (hidden/fixed or no stylus battery device)"
fi
[ -r /sys/power/mem_sleep ] && printf 'mem_sleep: %s\n' "$(cat /sys/power/mem_sleep)"
for z in /sys/class/thermal/thermal_zone*; do
    [ -e "$z/type" ] && printf '  thermal %s: %s\n' "$(cat "$z/type" 2>/dev/null)" "$(cat "$z/temp" 2>/dev/null)"
done
for b in /sys/class/backlight/*; do
    [ -d "$b" ] && printf '  backlight %s: brightness=%s max=%s\n' "$(basename "$b")" \
        "$(cat "$b/brightness" 2>/dev/null)" "$(cat "$b/max_brightness" 2>/dev/null)"
done
command -v zramctl >/dev/null && zramctl --output NAME,ALGORITHM,DISKSIZE,DATA 2>/dev/null || true
command -v swapon >/dev/null && swapon --show 2>/dev/null || true

section "Input devices"
echo '--- /proc/bus/input/devices (name/handlers) ---'
awk '/^N: Name=/{name=$0} /^H: Handlers=/{print name " | " $0}' /proc/bus/input/devices 2>/dev/null
if [ "$(id -u)" -eq 0 ]; then
    if command -v libinput >/dev/null; then
        echo '--- libinput list-devices ---'
        libinput list-devices 2>&1 | grep -E '^(Device|Kernel|Id|Capabilities|Tap-to-click|Scroll methods|Click methods|Size|Rotation)' || true
    fi
else
    echo '(run with sudo for libinput device details)'
fi

section "Audio"
if command -v aplay >/dev/null; then run aplay -l; fi
if command -v arecord >/dev/null; then run arecord -l; fi
if command -v wpctl >/dev/null; then
    echo '--- wpctl status (Audio/Video sections; client names omitted) ---'
    run_desktop wpctl status | awk '/^Audio/{show=1} show' | head -120
fi
if command -v amixer >/dev/null; then
    run amixer -c0 scontrols
fi

section "Network and Bluetooth (no SSID/MAC)"
run rfkill list
if command -v nmcli >/dev/null; then
    run nmcli -t -f DEVICE,TYPE,STATE device status
fi
if command -v systemctl >/dev/null; then
    run systemctl is-active NetworkManager.service bluetooth.service
fi

section "Tablet mode and dock"
printf 'Keyboard dock (04f2:1558): '
dock_found=0
for vf in /sys/bus/usb/devices/*/idVendor; do
    [ -r "$vf" ] || continue
    if [ "$(cat "$vf" 2>/dev/null)" = "04f2" ] && \
       [ "$(cat "$(dirname "$vf")/idProduct" 2>/dev/null)" = "1558" ]; then
        dock_found=1
        break
    fi
done
[ "$dock_found" -eq 1 ] && echo "attached" || echo "detached"
printf 'KWin tabletMode: '
run_desktop busctl --user get-property org.kde.KWin /org/kde/KWin org.kde.KWin.TabletModeManager tabletMode
printf 'KWin VirtualKeyboard mode (0=Never 1=NonMouseInput 2=AnyInput): '
run_desktop busctl --user get-property org.kde.KWin /VirtualKeyboard org.kde.kwin.VirtualKeyboard mode
printf 'Dock-mode user service: '
run_desktop systemctl --user is-active acer-switch3-dock-mode.service

section "Camera stack"
run bash -lc 'command -v cam >/dev/null && timeout 10 cam -l'
run lsmod
printf '\nCamera-related modules (filtered):\n'
grep -E '^(gc2355|gc5005|intel_ipu4|ambu_ipu_bridge|v4l2loopback|videodev|mc) ' /proc/modules 2>/dev/null | awk '{print "  " $1 " refcnt=" $3}' || true
printf '\nDevice nodes:\n'
for n in /dev/media0 /dev/video0 /dev/video32 /dev/video50 /dev/video51; do
    [ -e "$n" ] && printf '  present: %s\n' "$n" || printf '  missing: %s\n' "$n"
done
run systemctl is-active acer-camera-load.service acer-camera-load.timer acer-camera-resume.service
run systemctl is-enabled acer-camera-load.timer
printf '\nUser services:\n'
run_desktop_systemctl is-active wireplumber.service pipewire.service \
    acer-virtual-camera-manager.service camera-wireplumber-refresh.service

section "Recent kernel camera messages"
run_root sh -c "dmesg -T | grep -E 'ipu4|gc2355|gc5005|stream stop|stream open|stream close|ISYS reset|FIFO overflow|Frame sync' | tail -40"

section "Recent kernel warnings/errors (non-camera)"
run_root sh -c "dmesg -T --level=err,warn | grep -viE 'ipu4|gc2355|gc5005|csi2|sof_event' | tail -40"

section "Failed systemd units"
run systemctl --failed --no-pager
printf '\nFailed user units:\n'
run_desktop_systemctl --failed --no-pager

printf '\nDiagnostics complete.\n'
if [ -w /dev/tty ]; then
    printf 'Diagnostics saved to: %s\n' "$OUT" > /dev/tty 2>/dev/null || true
fi
if [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != "root" ]; then
    chown "$SUDO_USER:$SUDO_USER" "$OUT" 2>/dev/null || true
fi
