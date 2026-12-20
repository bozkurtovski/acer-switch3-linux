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
