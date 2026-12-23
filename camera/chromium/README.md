# Chromium / Google Meet camera support

Fedora's Chromium defaults to the V4L2 camera backend. On the Acer Switch 3
that enumerates all 48 raw `Intel IPU4 ISYS Capture` nodes, which cannot be
used directly by WebRTC and bury the usable cameras in the picker.

Enable Chromium's PipeWire camera backend so it uses the KDE
`org.freedesktop.portal.Camera` portal and sees only the two libcamera cameras
from WirePlumber:

```bash
sudo ./camera/chromium/enable-pipewire-camera.sh
```

This adds only `WebRtcPipeWireCamera` to `ENABLE_FEATURES` in
`/etc/chromium/chromium.conf` (a timestamped backup is kept); Fedora's
hardware-acceleration flags stay untouched. Fully quit all Chromium
windows/background processes and reopen Chromium. The first camera use may
show the KDE camera permission dialog; allow it.

Google Meet needs libcamera `6.ipu4.9` or newer. Older builds had two
problems: 24-bit RGB rows were padded to an 8-byte stride, and PipeWire
advertised a phantom 1592x1200 size while the IPU4 simple pipeline actually
produced 1596x1200. Both made Chromium read the camera buffer with the wrong
width/stride and show diagonally sheared/striped video in Meet while simple
camera previews could look fine.

V4L2-only applications (Zoom, etc.) should still select `Acer_Front` or
`Acer_Back`; never pick the raw `Intel IPU4 ISYS Capture` entries.

## Performance settings for the 4 GB / Apollo Lake tablet

`/etc/chromium/chromium.conf` keeps hardware acceleration enabled and adds:

- `--enable-gpu-rasterization --enable-zero-copy`
- `--enable-gpu-memory-buffer-video-frames`
- `--enable-accelerated-video-decode`
- `VaapiIgnoreDriverChecks,UseMultiPlaneFormatForHardwareVideo` for Intel VAAPI

Heavy background features (`MediaRouter` Cast discovery, `OptimizationHints`,
and the AI/Compose features) are disabled. Memory Saver is enabled through
`/etc/chromium/policies/managed/acer-switch3-performance.json`
(`HighEfficiencyModeEnabled` and `HardwareAccelerationModeEnabled`). Fully
quit and reopen Chromium after changing these settings.

