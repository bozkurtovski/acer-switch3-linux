# Acer Switch 3 (SW312-31) Linux support

A collection of Linux fixes and integrations for the Acer Switch 3
(`SW312-31`, Apollo Lake / Intel IPU4) on Fedora and other Linux
distributions. Each fix is self-contained in its own directory.

## Components

| Directory | What it fixes |
|---|---|
| [`camera/`](camera/README.md) | Full camera stack for the two built-in sensors (GC2355 front + GC5005 back on IPU4 `8086:5a88`): kernel driver with legacy Windows firmware ABI, sensor drivers, libcamera patches/tuning, Kamoso camera switcher, on-demand v4l2loopback cameras for Zoom, Plasma tray indicator, boot/timer and suspend-resume recovery. |
| [`auto-rotation/`](auto-rotation/README.md) | Screen auto-rotation / accelerometer mount matrix for Acer Switch 3 units whose BIOS reports DMI board `Tahiti` instead of `Tahiti_S` (observed with BIOS V1.15). |
| [`stylus-battery/`](stylus-battery/README.md) | Hides the phantom 0% stylus battery exposed by UPower from the Elan `04F3:24FE` touchscreen/stylus HID device (`POWER_SUPPLY_PRESENT=0`). |
| [`tablet-mode/`](tablet-mode/README.md) | Dock-aware on-screen keyboard for KDE Plasma Wayland: no automatic OSK on touch while the Chicony `04F2:1558` keyboard dock is attached; tapping text fields with the touchscreen opens the Plasma OSK once the dock is detached. |
| [`optimization/`](optimization/README.md) | 4 GB RAM / eMMC tuning: explicit `lzo-rle` RAM-sized zram, zram-friendly `vm.swappiness`/`page-cluster`, and lower dirty-page ratios for the eMMC. |

## Hardware status on Acer Switch 3 (SW312-31)

Tested on Fedora 45 KDE, BIOS V1.15, kernel `7.3.9-300.fc45.x86_64`:

| Component | Status | Notes |
|---|---|---|
| Cameras (GC2355 front + GC5005 back, IPU4) | **Works** with `camera/` | Kernel stack, libcamera, Kamoso, Zoom virtual cameras and tray indicator. 5 MP GC5005 mode hidden; low light drops GC5005 to ~24 fps. |
| Screen auto-rotation | **Works** with `auto-rotation/` | BOSC0200 accelerometer, DMI board `Tahiti`; `monitor-sensor` reports orientation. |
| Touchscreen + active stylus | Works | Elan `04F3:24FE`, `hid-multitouch`; phantom 0% stylus battery hidden with `stylus-battery/`. |
| Detachable keyboard + touchpad | Works | Chicony `04F2:1558`; upstream libinput Acer quirk sets keyboard as internal. Tap-to-click is a user preference in KDE. |
| Tablet mode / on-screen keyboard | **Works** with `tablet-mode/` | No `SW_TABLET_MODE` switch; KWin derives tablet mode from touch/pointer devices. The user service disables automatic OSK on touch while the dock is attached and enables it when detached. |
| Audio | Works (recognized) | Realtek ALC256 with speaker, headphone and internal/external mic routes; test speaker/mic/headset on your unit. |
| Wi-Fi | Works | Intel Wireless-AC 7265 (`iwlwifi`, firmware loaded, 5 GHz association). |
| Bluetooth | Hardware/firmware works | Intel `8087:0a2a`; disabled in the tested session via `rfkill` soft-block (user toggle). |
| Battery / charging | Works | `BAT0` reporting state, capacity, health and charge rate; `ADP1` line power. |
| Backlight | Works | `intel_backlight` with brightness control. |
| Temperature / power management | Works | `coretemp`, `INT3400`, `iwlwifi` thermal zones; `thermald` and zram swap active. |
| eMMC + SD card reader | Works | eMMC root and SDXC card detected cleanly; `fstrim.timer` enabled. |
| Suspend / resume | Partially validated | `mem_sleep=deep`; camera resume recovery unit tested, full hardware suspend/resume not exhaustively tested. |
| Known harmless noise | Info | ACPI `WMBF` method and GPIO debounce warnings; `iio-sensor-proxy` initial trigger/buffer warning while sensor data still works; camera CSI2 start-of-stream warnings. |

## Diagnostics

Collect a privacy-friendly report before opening an issue:

```bash
sudo ./diagnostics/collect-info.sh -o ~/acer-switch3-info.txt
```

The report includes DMI, kernel, project files, accelerometer/hwdb state,
UPower/battery/thermal data, input devices (`libinput` when run as root),
audio sinks/devices, Wi-Fi/Bluetooth status, camera stack status and failed
systemd units. It avoids SSID, MAC addresses, hostname and network addresses;
still review the file once before attaching it publicly.

## Quick install per fix

### Auto-rotation (hwdb)

```bash
sudo ./auto-rotation/install.sh
```

### Stylus phantom battery (UPower rebuild)

```bash
sudo dnf install -y libgudev1-devel polkit-devel meson gettext
./stylus-battery/upower/rebuild-upower.sh
```

### Dock-aware on-screen keyboard (KDE Plasma Wayland)

```bash
sudo ./tablet-mode/install.sh
```

### Performance / zram tuning

```bash
sudo ./optimization/install.sh
```

### Camera stack

The camera firmware binary is proprietary and is not included in this
repository. See [`camera/firmware/README.md`](camera/firmware/README.md) for
the required checksum and acquisition instructions, then follow
[`camera/HOWTO.md`](camera/HOWTO.md) (run commands from inside `camera/`).

```bash
cd camera
# build kernel modules and libcamera/Kamoso RPMs as described in HOWTO.md
sudo ./install-persistent.sh
```

## Supported hardware and scope

The fixes target the **Acer Switch 3 (SW312-31)**. The IPU4 kernel driver,
legacy ABI support, libcamera simple-pipeline work and userspace integration in
`camera/` are reusable for other Apollo Lake IPU4 devices, but are **not a
universal IPU4 camera solution**: other machines usually have different
sensors, ACPI/I2C/CSI-2 mappings, firmware ABI and tuning. The auto-rotation
fix applies to units with BOSC0200 accelerometer and DMI board `Tahiti`; the
stylus-battery patch applies to UPower on systems exposing absent device-scope
power supplies.

## License

Original project code and documentation are **GPL-2.0-or-later** unless a
file says otherwise. See [`LICENSE`](LICENSE) and [`NOTICE.md`](NOTICE.md) for
component-specific upstream licenses (ipu4-driver GPL-2.0-only, libcamera
patches LGPL-2.1-or-later, Kamoso/Plasma upstream licenses, UPower
GPL-2.0-or-later). Acer firmware binaries are not part of this repository and
are not GPL-licensed.
