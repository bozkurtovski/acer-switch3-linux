# How-to: make the Acer Switch 3 (SW312-31) cameras work on Fedora

> This is the camera component of the umbrella
> [`acer-switch3-linux`](https://github.com/bozkurtovski/acer-switch3-linux)
> repository. Run all commands below from inside the `camera/` directory.

This guide describes a complete local setup for the two built-in cameras on
the Acer Switch 3 (`SW312-31`, Apollo Lake IPU4 `8086:5a88`):

- front: GalaxyCore **GC2355** (`ACPI CAM5`, CSI-2 port 4, 1 lane)
- back: GalaxyCore **GC5005** (`ACPI CAM3`, CSI-2 port 0, 2 lanes, mounted 180°)

It was developed on Fedora 45 KDE with kernel
`7.3.9-300.fc45.x86_64`. The kernel modules are tied to the running kernel
version, so rebuild them after every kernel update.

> **Warning:** this is an out-of-tree driver + local package rebuild setup.
> It uses the original Acer Windows IPU4 firmware (`ipu4_cpd_b0.bin`) and the
> `Kleist/ipu4-driver` tree with a legacy Windows IPU4 ABI implementation.
> The firmware is extracted from Acer's Windows camera package; check its
> redistribution terms before publishing it in a public repository.

---

## 1. What the setup consists of

| Layer | What was done |
|---|---|
| Firmware / ABI | Original Acer Windows CPD firmware (`fw_pkg_date 0x20171122`) with the old IPU4 wire ABI: two queue types (proxy + message), legacy send tokens, old stream/frame config layouts and 8 message queues. |
| Kernel driver | Patched `Kleist/ipu4-driver`: ACPI bridge/CAM5+CAM3 mapping, MCLK setup, legacy firmware ABI support, silent ISYS reset, and an active-buffer drain before `STREAM_FLUSH` to avoid missing `STREAM_FLUSH_ACK` timeouts. |
| Sensors | Out-of-tree V4L2 drivers for GC2355 and GC5005: exposure, analogue gain, blanking, orientation/rotation; GC5005 hardware HFLIP/VFLIP and correct Bayer-order reporting for its 180° mounting. |
| libcamera | Fedora libcamera 0.7.2 rebuilt with patches: IPU4 simple-pipeline support, GC2355/GC5005 gain helpers, full-frame software-ISP output (no cropped preview), static sensor properties, per-sensor tuning YAML files with initial AWB gains and CCM, dropping of errored/initial warm-up frames, and initial ISP parameters prepared before the first frame. |
| Kamoso | Fedora Kamoso 26.12.0 rebuilt with a camera selector (toolbar + effects drawer), stable camera IDs, and no mirroring for the back camera. |
| Zoom / V4L2 apps | `v4l2loopback` virtual devices `Acer_Front` (`/dev/video50`) and `Acer_Back` (`/dev/video51`), fed on demand from libcamera via `virtual-camera-manager.py`; idle placeholders keep CPU low and cameras suspended. |
| Desktop integration | WirePlumber hides raw IPU4 and loopback nodes so PipeWire/GStreamer apps see only the two libcamera cameras; udev skips `v4l_id` on raw IPU4 nodes and hides them from GStreamer. |
| Tray icon | Custom Plasma Camera Indicator applet that shows the tray icon only while a camera is actually running, not merely present/idle. |
| Boot / resume | systemd timer + retrying loader at boot; before sleep the IPU4 camera stack is unloaded (and the bmc150 accelerometer unbound), then a non-blocking resume service reloads/reprobes them after wake. |
| Telegram | Official static Telegram Desktop under `/opt/telegram-desktop` because the RPMFusion package conflicts with system Qt 6.12. |

---

## 2. Prerequisites

On Fedora 45:

```bash
sudo dnf install -y \
    kernel-devel kernel-headers gcc make \
    meson ninja-build rpm-build rpmdevtools \
    libevent-devel gnutls-devel libyaml-devel systemd-devel \
    python3-jinja2 python3-ply python3-pyyaml \
    v4l2loopback v4l2-ctl gstreamer1-plugins-base \
    gstreamer1-plugins-good pipewire wireplumber \
    libplasma-devel kf6-kpackage-devel \
    cmake extra-cmake-modules
```

You also need the project files from this repository:

- `firmware/ipu4_cpd_b0.bin` — expected SHA-256:
  `e9a9b2085adc18dd23cbabb2be701a5fff0ded465a9dbb5469e91ecc9dbad262`
- `ipu4-driver/` — patched driver source tree
- `drivers/` — GC2355/GC5005 sensor drivers
- `libcamera/`, `kamoso/`, `plasma-cameraindicator/`
- `systemd/`, `udev/`, `wireplumber/`
- `install-persistent.sh`, `acer-camera-load.sh`, `acer-camera-suspend.sh`,
  `acer-camera-resume.sh`
- `virtual-camera-manager.py`

### User and build directory configuration

The scripts detect the desktop user via `ACER_CAMERA_USER`, `SUDO_USER`, or
the first regular account. The default build root is `~/acer-cam-build`; set
`ACER_CAM_BUILD_DIR` to use another location:

```bash
export ACER_CAM_BUILD_DIR="$HOME/acer-cam-build"
export ACER_CAMERA_USER="$USER"     # optional override for root-run units
```

The firmware binary (`firmware/ipu4_cpd_b0.bin`) is not included in this
repository because it comes from Acer's Windows driver package; follow
`firmware/README.md` to place it and verify its SHA-256 before running
`install-persistent.sh`.

---

## 3. Build the kernel modules

Copy the sources into the build tree and build serially (low-RAM machines):

```bash
cp -a ipu4-driver/kernel/ipu4/. ~/acer-cam-build/ipu4/
cp -a drivers/. ~/acer-cam-build/drivers/

cd ~/acer-cam-build/ipu4
nice -n 10 make -j1 KERNEL_SRC=/lib/modules/$(uname -r)/build

cd ~/acer-cam-build/drivers
nice -n 10 make -C /lib/modules/$(uname -r)/build M=$PWD -j1 modules
```

This produces:

- `~/acer-cam-build/ipu4/ambu-ipu-bridge.ko`
- `~/acer-cam-build/ipu4/intel-ipu4.ko`
- `~/acer-cam-build/ipu4/intel-ipu4-isys.ko`
- `~/acer-cam-build/drivers/gc2355.ko`
- `~/acer-cam-build/drivers/gc5005.ko`

Run `install-persistent.sh` to install them into
`/lib/modules/$(uname -r)/extra/acer-camera`.

---

## 4. Build and install libcamera

```bash
./libcamera/rebuild-libcamera.sh
```

This downloads Fedora's libcamera 0.7.2 SRPM, applies the project patches
(`2001` IPU4 simple pipeline, `2002` sensor helpers, `2003` full-frame output,
`2004` tuning + static sensor properties, `2005` drop errored/warm-up frames,
`2006` initial ISP parameters, `2007` unpadded 24-bit RGB stride,
`2008` skip packed Bayer duplicate configs), builds the RPMs serially, and
upgrades `libcamera`, `libcamera-ipa` and `libcamera-tools` (release
`6.ipu4.9` at the time of writing).

Patches are in `libcamera/`.

---

## 5. Build Kamoso (optional, for the camera switcher)

```bash
./kamoso/rebuild-kamoso.sh
```

This rebuilds `kamoso-26.12.0-1.ipu4.3` with the camera selector, full
pipeline rebuild on camera switch, and back camera mirroring fix.

---

## 6. Build the custom Plasma camera indicator (optional)

The prebuilt `.so` is in `plasma-cameraindicator/`; to rebuild it:

```bash
mkdir -p ~/acer-cam-build/cameraindicator
cmake -S plasma-cameraindicator -B ~/acer-cam-build/cameraindicator
cmake --build ~/acer-cam-build/cameraindicator -j1
```

Copy the resulting `org.kde.plasma.cameraindicator.so` to
`plasma-cameraindicator/`, then rerun `install-persistent.sh` to install it to
`/usr/lib64/qt6/plugins/plasma/applets/`.

The applet sets `Plasmoid.status` to `ActiveStatus` only when
`monitor.runningCount > 0`; the stock applet also shows an icon when cameras
are merely idle.

---

## 7. Install persistent integration

```bash
sudo ./install-persistent.sh
```

This installs and configures:

- `/lib/firmware/ipu4_cpd_b0.bin` and the kernel modules
- `/etc/modprobe.d/acer-camera.conf` (prevents early udev auto-loading)
- `/usr/local/sbin/acer-camera-load.sh` + `acer-camera-load.timer`
  (`OnBootSec=10`, service retries on failure)
- `/usr/local/sbin/acer-camera-suspend.sh`,
  `/etc/systemd/system/acer-camera-suspend.service` (linked into
  `sleep.target.wants`, unloads the IPU4 stack before suspend),
  `/usr/local/sbin/acer-camera-resume.sh`,
  `/etc/systemd/system/acer-camera-resume.service` and the
  `/usr/lib/systemd/system-sleep/acer-camera` hook
- `/etc/udev/rules.d/60-persistent-v4l.rules` (skip `v4l_id` on IPU4 nodes),
  `99-acer-ipu4-hide-v4l.rules` (hide raw nodes from GStreamer),
  `99-acer-v4l2loopback.rules` (permissions/uaccess for virtual cameras)
- `/etc/wireplumber/wireplumber.conf.d/50-acer-ipu4.conf` (hide raw IPU4
  nodes and loopback virtual cameras from PipeWire/GStreamer)
- `/usr/share/libcamera/ipa/simple/gc2355.yaml` and `gc5005.yaml`
- `/usr/local/bin/acer-virtual-camera-manager.py` and user services
  `camera-wireplumber-refresh.service`,
  `acer-virtual-camera-manager.service`

---

## 8. Reboot and verify

Reboot (or wait for the boot timer and user services), then:

```bash
cam -l
# Expected:
# 1: Internal front camera  (\_SB_.PCI0.I2C4.CAM5)
# 2: Internal back camera   (\_SB_.PCI0.I2C4.CAM3)

cam -c 1 --capture=10 --file=/tmp/front-#.ppm
cam -c 2 --capture=10 --file=/tmp/back-#.ppm

wpctl status | grep -iE 'kamera|camera|gc2355|gc5005'
# Expected two libcamera nodes / sources:
#   gc5005  [libcamera]   -> Yerleşik Arka Kamera
#   gc2355  [libcamera]   -> Yerleşik Ön Kamera

ls -l /dev/video50 /dev/video51
# Acer_Front and Acer_Back v4l2loopback devices
```

Check the kernel log after camera open/close cycles; it should not contain
`stream stop time out`, `stream close error: 3`,
`buffer list not empty, needs isys reset`, or `ISYS reset done`.

```bash
journalctl -k --since "5 minutes ago" | \
    grep -E 'stream stop time out|stream close error|buffer list not empty|ISYS reset'
```

### Kamoso

Open Kamoso; use the **Switch Camera** toolbar button or the camera dropdown
in the effects drawer. Only the two libcamera cameras should be listed.

### Zoom / V4L2-only apps

Select `Acer_Front` or `Acer_Back` in Zoom's camera settings. The virtual
camera manager starts the live libcamera feed only when the device is opened
and returns to a black placeholder when closed. The libcamera camera goes
back to `suspended` and the Plasma tray camera icon disappears.

### Plasma tray indicator

- Idle: no camera tray icon.
- While Kamoso/Zoom/other app is capturing: camera icon appears
  (`camera-on-symbolic`).

---

## 9. Architecture notes and limitations

- **Stream stop timeout fix:** the legacy 2017 firmware frequently omitted
  `STREAM_FLUSH_ACK` if `STREAM_FLUSH` arrived while capture buffers were
  still in flight. `ipu6_isys_stop_stream_firmware()` now waits (up to 1 s)
  for all active buffers to be returned before sending FLUSH. This removed
  the repeated 2 s timeouts and the forced ISYS reset in normal use. A very
  abrupt PipeWire client disconnect can still rarely trigger one timeout,
  which the existing ISYS reset path recovers automatically.
- **GC5005 frame rate:** 30.04 fps at short exposure; in dim rooms AGC
  reaches maximum exposure and the sensor extends frame time to ~41.6 ms
  (~24 fps). This is normal sensor behavior rather than a PLL error.
- **GC5005 5 MP mode:** 2592x1944 register table exists in
  `drivers/gc5005_regs.h` but is not validated and stays hidden.
- **Startup warm-up:** the first eight GC2355/GC5005 raw frames are dropped
  by libcamera while the sensor and CSI-2 link settle; this hides the
  initial corrupted/colour-shifted frames that previously caused Kamoso
  freezes and magenta/green flashes.
- **Raw IPU4 nodes:** `/dev/video0..47` still exist and appear in
  `v4l2-ctl --list-devices`; they are hidden from WirePlumber/GStreamer.
  Direct-V4L2 apps such as Zoom should choose `Acer_Front`/`Acer_Back`.
- **Color tuning:** `gc2355.yaml`/`gc5005.yaml` enable a simple-ISP CCM with
  generic warm/daylight matrices. They improve saturation compared with
  uncalibrated AWB-only output, but are not colorimeter-calibrated for each
  panel/lens. Replace the matrices with measured values if you have a color
  target.
- **Suspend/resume:** the custom IPU4 PCI driver's system-resume callback
  fails with `Failed to get runtime PM`, leaving the camera hardware in a bad
  state and freezing the system shortly after wake; the bmc150 accelerometer
  also fails its resume write. `acer-camera-suspend.service` therefore stops
  camera consumers, unloads the IPU4 modules and unbinds the accelerometer
  before S3, and `acer-camera-resume.service` reprobes them cleanly after
  wake. Reloading takes a few seconds; camera applications opened before
  suspend should be restarted after resume.
- **Kernel updates:** rebuild and reinstall both kernel module sets after
  every kernel upgrade.
- **Module reload helper:** always stop WirePlumber as the desktop user
  before unloading modules; otherwise it keeps `/dev/media0` open and leaves
  stale software nodes such as `GCSN2355-4`.

---

## 10. Troubleshooting

### `modprobe ambu_ipu_bridge` fails with duplicate software node

A previous unload left `/sys/kernel/software_nodes/GCSN2355-4` or
`GCSN5005-0`. A reboot clears it. For a scripted reload, stop the user
WirePlumber service first:

```bash
systemctl --user stop wireplumber.service
sudo modprobe -r gc2355 gc5005 intel_ipu4_isys intel_ipu4 ambu_ipu_bridge
sudo modprobe ambu_ipu_bridge
sudo modprobe intel_ipu4 && sleep 2
sudo modprobe intel_ipu4_isys && sleep 2
sudo modprobe gc2355 && modprobe gc5005
systemctl --user start wireplumber.service
```

### Raw IPU4 nodes show up / `v4l_id` causes errors at boot

Make sure the udev overrides from `udev/` are installed and reload udev:

```bash
sudo udevadm control --reload-rules
sudo udevadm trigger --subsystem-match=video4linux
```

### Camera works in `cam` but not in PipeWire apps

Restart WirePlumber as your user:

```bash
systemctl --user restart wireplumber.service
# or trigger the project refresh unit:
systemctl --user start camera-wireplumber-refresh.service
```

### Kamoso opens frozen, black/white, or with magenta/green colours

This was caused by libcamera completing requests with uninitialised buffers
when early IPU4 frames had CSI-2 errors, and by unstable sensor start-up
frames. Make sure libcamera `6.ipu4.9` or newer is installed:

```bash
rpm -q libcamera libcamera-ipa
systemctl --user restart wireplumber.service
```

Then verify that `pipewiresrc` delivers clean frames and that `cam` captures
after the first few warm-up frames:

```bash
cam -l
cam -c 1 --capture=10 --file=/tmp/front-#.ppm
```

### System freezes after wake from suspend

Make sure the sleep-time cleanup and recovery units are installed and enabled:

```bash
systemctl status acer-camera-suspend.service acer-camera-resume.service
systemctl is-enabled acer-camera-suspend.service
```

Before suspend the logs should show `IPU4 camera stack unloaded before sleep`;
after resume `camera stack missing after resume; reloading` followed about
5–10 seconds later by `camera resume handling started`, and `cam -l` should
list both cameras again. If a camera app was open during suspend, close and
reopen it after wake.

### Chromium / Google Meet lists many IPU4 cameras and none work

Fedora Chromium uses the V4L2 camera backend by default, so it sees all raw
`Intel IPU4 ISYS Capture` nodes and cannot capture from them. Enable the
PipeWire camera portal backend:

```bash
sudo ./chromium/enable-pipewire-camera.sh
```

Then completely quit and reopen Chromium. Allow the KDE camera permission
dialog on first use; Chromium should now list only the two libcamera cameras.
If you use a V4L2-only browser/app, select `Acer_Front` or `Acer_Back` from
the virtual cameras instead. The virtual camera manager also handles rapid
open/close from multiple camera scanners without crashing.

### Zoom does not see a usable camera

Use `Acer_Front` or `Acer_Back`; do not select raw `Intel IPU4 ISYS Capture`
nodes. Check the manager:

```bash
systemctl --user status acer-virtual-camera-manager.service
journalctl --user -u acer-virtual-camera-manager.service -n 50
```

### Reapplying everything

```bash
sudo ./install-persistent.sh
```
