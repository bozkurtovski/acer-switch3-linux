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

This adds `WebRtcPipeWireCamera` to `ENABLE_FEATURES` and the stable video flags (`--disable-gpu-memory-buffer-video-frames --disable-accelerated-video-encode`) to
`/etc/chromium/chromium.conf` (a timestamped backup is kept). Fully quit all
Chromium windows/background processes and reopen Chromium. The first camera
use may show the KDE camera permission dialog; allow it.

V4L2-only applications (Zoom, etc.) should still select `Acer_Front` or
`Acer_Back`; never pick the raw `Intel IPU4 ISYS Capture` entries.

