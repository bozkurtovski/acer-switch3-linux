# Acer Switch 3 (SW312-31) IPU4 cameras on Fedora

> This is the camera component of the umbrella
> [`acer-switch3-linux`](https://github.com/bozkurtovski/acer-switch3-linux)
> repository. Run all commands below from inside the `camera/` directory.

Working setup for the two built-in sensors on the Acer Switch 3
(`SW312-31`, Apollo Lake IPU4 `8086:5a88`, GC2355 front + GC5005 back)
under Fedora 45 KDE.

## Supported hardware and scope

This repository targets the **Acer Switch 3 (SW312-31)** with the GC2355 front
and GC5005 back sensors. The IPU4 driver/base, legacy ABI support, libcamera
simple-pipeline work and userspace integration are reusable for other Apollo
Lake IPU4 devices, but they are **not automatically a universal IPU4 camera
solution**: other machines usually have different sensors (e.g. OVxxxx),
different ACPI/I2C/CSI-2 mappings, a different IPU4 firmware image/ABI and
different tuning. Those devices need their own sensor driver, ACPI bridge
mapping, firmware and calibration.

## Components

- `firmware/`: checksum and acquisition instructions for the original Acer
  Windows IPU4 firmware (`ipu4_cpd_b0.bin`). The proprietary binary itself is
  not redistributed in this repository.
- `ipu4-driver/`: patched `Kleist/ipu4-driver` tree with the legacy Windows ABI
  support, custom ACPI bridge/MCLK setup, and sensor drivers.
  - The legacy-ABI stream stop now waits for already-submitted capture buffers
    to drain before sending `STREAM_FLUSH`. The 2017 firmware often omits
    `STREAM_FLUSH_ACK` when FLUSH arrives while frames are still in flight;
    this previously caused 2 s stop timeouts, stream-close error 3 and an ISYS
    reset on nearly every close. With the drain wait those errors are gone in
    normal `cam`/Kamoso/Zoom use; only a very abrupt PipeWire client disconnect
    can still rarely hit a single timeout, which is recovered quickly. If the
    firmware does wedge completely, the next stream start now performs a
    pre-start ISYS reset even when PipeWire/Kamoso kept the video nodes open
    from an earlier session.
- `drivers/gc2355.c`, `drivers/gc5005.c`: V4L2 sensor drivers with exposure,
  analogue gain, mandatory blanking controls, orientation and rotation.
  The back GC5005 is mounted rotated 180 degrees; its driver exposes
  HFLIP/VFLIP controls so libcamera flips it in hardware to the upright
  orientation automatically, and reports the resulting Bayer order
  (RGGB when both flips are active) to libcamera so debayering keeps
  the correct colors.
  - GC5005 runs at 30 fps when exposure is short; in dim light the AGC
    extends exposure and the sensor drops to ~24 fps, as expected.
    The 2592x1944 (5 MP) mode is not validated and stays hidden.
- `libcamera/`: Fedora libcamera 0.7.2 rebuilt as release `6.ipu4.9` with:
  - `intel-ipu4` / `intel-ipu4-isys` simple-pipeline support,
  - GC2355/GC5005 gain helpers,
  - full-frame-only software ISP output (avoids cropped/zoomed previews),
  - GC2355/GC5005 static sensor properties (pixel size, control delays),
  - per-sensor simple-IPA tuning files `gc2355.yaml` and `gc5005.yaml`
    with initial AWB gains, zero initial black level, and CCM matrices for
    warm (2856 K) and daylight (6500 K) lighting, installed in
    `/usr/share/libcamera/ipa/simple/`,
  - errored raw frames are dropped instead of completing requests with
    uninitialised, corrupted buffers (fixes Kamoso freezing on black/white
    frames and PipeWire “Buffer corrupted” stalls),
  - the first eight GC2355/GC5005 frames are discarded while the sensor and
    CSI-2 link settle, so the first visible frame has stable colours instead
    of magenta/green corruption,
  - initial ISP parameters (AWB gains, CCM, gamma, black level) are prepared
    before the first frame instead of after a few frames,
  - 24-bit RGB software ISP output uses an unpadded stride (`width * 3`),
    matching Chromium/WebRTC's PipeWire camera backend,
  - duplicate packed Bayer (`pRAA`/`pBAA`) pipeline configs are skipped when
    the IPU4 driver also exposes the unpacked format, so PipeWire only
    advertises the real 1596x1200 output instead of a phantom 1592x1200
    (fixes the diagonally sheared/striped camera image in Chromium/Meet).
- `kamoso/`: Fedora Kamoso 26.12.0 rebuild (`1.ipu4.3`) with a camera selector in the
  effects drawer, a **Switch Camera** toolbar action, stable camera IDs, and
  no horizontal mirroring for the back camera.
- `plasma-cameraindicator/`: locally rebuilt Plasma Camera Indicator applet.
  The stock applet sets `ActiveStatus` whenever cameras exist (even idle);
  the local build only sets `ActiveStatus` while `monitor.runningCount > 0`,
  so the tray icon appears only while a camera is actually in use.
- `virtual-camera-manager.py`: on-demand `v4l2loopback` feeder for Zoom and
  other V4L2-only apps. GStreamer pipelines use `-e` and are stopped with
  SIGINT so live feeds shut down cleanly.
- `systemd/`, `udev/`, `wireplumber/`, `acer-camera-load.sh`,
  `acer-camera-resume.sh`, `install-persistent.sh`: persistent module loading,
  suspend/resume recovery, and PipeWire/WirePlumber integration.

## Building kernel modules

```bash
# Build tree layout (default; override with ACER_CAM_BUILD_DIR)
mkdir -p ~/acer-cam-build/{ipu4,drivers}
cp -a ipu4-driver/kernel/ipu4/. ~/acer-cam-build/ipu4/
cp -a drivers/. ~/acer-cam-build/drivers/

# IPU4 modules
cd ~/acer-cam-build/ipu4
nice -n 10 make -j1 KERNEL_SRC=/lib/modules/$(uname -r)/build

# Sensor modules
cd ~/acer-cam-build/drivers
nice -n 10 make -C /lib/modules/$(uname -r)/build M=$PWD -j1 modules
```

## Installing persistently

```bash
sudo ./install-persistent.sh
```

This installs:

- firmware (must be placed in `firmware/ipu4_cpd_b0.bin` first; see
  `firmware/README.md`), kernel modules and the modprobe blacklist;
- boot loader `/usr/local/sbin/acer-camera-load.sh` with an explicit i2c bind
  fallback (in case a sensor module was still loaded during a retry), run by
  `acer-camera-load.timer` (`OnBootSec=10`); the service retries failed runs
  every 10 s with `Restart=on-failure`;
- suspend/resume handling: `acer-camera-suspend.service` runs before
  `sleep.target` and cleanly stops the virtual camera manager and WirePlumber,
  unloads the IPU4 camera modules, and unbinds the bmc150 accelerometer so
  their broken system-resume paths are skipped. On resume the systemd-sleep
  hook `/usr/lib/systemd/system-sleep/acer-camera` (and the prepare service's
  `ExecStopPost`) queues `acer-camera-resume.service`, which reloads the
  camera stack, rebinds the accelerometer, restarts the virtual camera
  manager and refreshes WirePlumber;
- udev rules that stop `v4l_id` probing on raw IPU4 nodes and hide those nodes
  from GStreamer, plus permissions/udev rules for `v4l2loopback`;
- WirePlumber rules that hide both raw IPU4 nodes and the virtual loopback
  cameras (so PipeWire/GStreamer apps list only the two libcamera cameras);
- the custom Plasma Camera Indicator applet;
- libcamera tuning YAMLs for both sensors;
- the user `camera-wireplumber-refresh.service`,
  `acer-virtual-camera-manager.service`, and `v4l2loopback` configuration.

## Rebuilding libcamera

```bash
./libcamera/rebuild-libcamera.sh
```

Builds serial RPMs from the Fedora 0.7.2 SRPM with the project patches
(`2001` IPU4 simple pipeline, `2002` sensor helpers, `2003` full-size output,
`2004` tuning files and static sensor properties) and upgrades `libcamera`,
`libcamera-ipa` and `libcamera-tools` together.

## Usage

- `cam -l` should list:
  - `Internal front camera`
  - `Internal back camera`
- `cam -c 1 --capture=10 --file=/tmp/front-#.ppm`
- `cam -c 2 --capture=10 --file=/tmp/back-#.ppm`
- KDE Kamera (`kamoso`) uses the PipeWire libcamera camera nodes. The
  `camera-wireplumber-refresh.service` unit waits for the IPU4 driver, and
  restarts WirePlumber only when one of the two cameras is missing from
  PipeWire, so a Kamoso window restored at login is not interrupted.
  Use the **Switch Camera** toolbar button or the camera dropdown at the top
  of the left effects drawer to switch between the front and back cameras.
- The Plasma tray camera indicator is visible only while a camera is active
  (Kamoso/Zoom/any PipeWire camera consumer); when idle no tray icon is shown.
- Chromium / Google Meet: Fedora Chromium defaults to V4L2 and lists every raw
  IPU4 capture node. Enable the PipeWire camera/portal backend with
  `sudo ./chromium/enable-pipewire-camera.sh` (adds
  `WebRtcPipeWireCamera` to `/etc/chromium/chromium.conf`), then fully restart
  Chromium. It will list only the two libcamera cameras and may ask for KDE
  camera permission once.

## Sensor timing notes

- GC2355 front: 1 lane @ 420 MHz, 1592x1200 / 1596x1200 full-frame software
  ISP output, `hts_def=0x08cc`, `vts_def=0x04d9`; measured ~30 fps. The first
  frame can be dark while exposure settles.
- GC5005 back: 2 lanes @ 432 MHz, 1296x972 preview mode, `hts_def=2416`,
  `vts_def=992`, `GC5005_PIXEL_RATE=72000000`; measured 30.04 fps at short
  exposure and ~24 fps when AGC is at maximum exposure in low light. The
  hardware HFLIP/VFLIP settings correct the 180-degree mounting and the
  reported Bayer order is `RGGB` when both flips are active.

## Rebuilding Kamoso

```bash
./kamoso/rebuild-kamoso.sh
```

Builds and upgrades the local `kamoso-26.12.0-1.ipu4.3` RPM with the camera
selector, pipeline rebuild on camera switch, and back-camera mirror fixes.

## Virtual cameras for Zoom / V4L2-only apps

`v4l2loopback` provides two virtual cameras:

- `Acer_Front` -> `/dev/video50`
- `Acer_Back` -> `/dev/video51`

`virtual-camera-manager.py` (run by
`acer-virtual-camera-manager.service`) keeps low-CPU black placeholder
producers running so V4L2 apps can open the devices, and switches to the real
libcamera feed only when an application actually opens the virtual camera.
When the last consumer closes it, the live feed is stopped cleanly (GStreamer
`-e` + SIGINT) and the libcamera camera returns to suspended state, so the
desktop camera indicator disappears when the cameras are not in use.

Raw V4L2 nodes from the IPU4 PCI device are intentionally disabled in
WirePlumber and hidden from GStreamer's `v4l2deviceprovider`, so
GStreamer/PipeWire apps see only the two libcamera cameras
(`Yerleşik Ön Kamera`, `Yerleşik Arka Kamera`). The virtual cameras are hidden
from WirePlumber as well to avoid duplicates in PipeWire apps, while Zoom and
other direct-V4L2 apps can still open `/dev/video50` and `/dev/video51`.
`v4l2-ctl --list-devices` still shows the raw IPU4 capture nodes alongside the
two virtual cameras; direct-V4L2 applications should select `Acer_Front` or
`Acer_Back`.

The udev rule `udev/60-persistent-v4l.rules` overrides the system rule to skip
`v4l_id` on IPU4 nodes; probing those nodes otherwise caused firmware
close/reset timeouts during boot and `udevadm trigger`.

The desktop user is detected automatically from `SUDO_USER` (or the first
regular user); set `ACER_CAMERA_USER` to override it. The build directory
defaults to `~/acer-cam-build` and can be overridden with
`ACER_CAM_BUILD_DIR`.

## Licensing

Original scripts, documentation and project-specific code are licensed under
**GPL-2.0-or-later** unless a file says otherwise. The patched IPU4 kernel
driver files are derived from `Kleist/ipu4-driver` and remain
**GPL-2.0-only**; libcamera patches keep libcamera's
**LGPL-2.1-or-later** license; Kamoso and Plasma camera indicator changes
follow their upstream licenses (GPL-2.0-or-later / KDE licenses). See
`NOTICE.md` for details. The Acer firmware binary is proprietary and is not
covered by the GPL; do not redistribute it unless you have the right to do so.

## Telegram Desktop

The RPMFusion `telegram-desktop` package conflicts with Fedora's Qt 6.12.
The official static Telegram Desktop build is installed at
`/opt/telegram-desktop` with `/usr/local/bin/telegram-desktop`. Telegram
registers its own desktop entry and icons under `~/.local/share` when it
starts, so no separate system `.desktop` file is installed (having both
created duplicate menu entries). A short GUI launch test starts and stays
running; the Qt Wayland EGL warning is harmless (no `EGL_WL_bind_wayland_display`
extension on this compositor).
