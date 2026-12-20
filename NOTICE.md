# Licensing and third-party notices

This repository is a collection of local integration/port work and fixes for
the Acer Switch 3 (SW312-31). Each component keeps its upstream licenses:

| Part | License | Notes |
|---|---|---|
| Top-level docs/scripts, `auto-rotation/`, `stylus-battery/` patch and scripts | **GPL-2.0-or-later** | See `LICENSE`. |
| `camera/` original scripts, docs, configs, `virtual-camera-manager.py`, `drivers/gc2355.c`, `drivers/gc5005.c` | **GPL-2.0-or-later** | See `camera/LICENSE` and `camera/NOTICE.md`. |
| `camera/ipu4-driver/` (patched `Kleist/ipu4-driver`, including `kernel/ipu4/*`) | **GPL-2.0-only** where marked in file SPDX headers | Derived from `Kleist/ipu4-driver` (https://github.com/Kleist/ipu4-driver); keep upstream copyright/license notices. |
| `camera/libcamera/` patches (`2001`–`2004`) and spec | **LGPL-2.1-or-later** (upstream libcamera) | Patches apply to Fedora's libcamera package. |
| `camera/kamoso/` patches and spec | Upstream Kamoso licenses (**GPL-2.0-or-later**, LGPL-2.1, GFDL-1.2-or-later) | See `camera/kamoso/kamoso.spec`. |
| `camera/plasma-cameraindicator/` | **GPL-2.0-or-later** | Derived from KDE Plasma's Camera Indicator applet, © Fushan Wen and contributors. |
| `stylus-battery/upower/` patch/spec | **GPL-2.0-or-later** (UPower) | Patch applies to Fedora's UPower package. |
| Acer firmware (`firmware/ipu4_cpd_b0.bin`) | **Not included / proprietary** | Not covered by the GPL; see `camera/firmware/README.md`. |

## Firmware and non-free components

The Acer Windows camera driver package and its firmware (`ipu4_cpd_b0.bin`,
`cpd_component_signed.bin`, `iacamera64.sys`, etc.) are proprietary Acer/Intel
components. They are not part of this GPL project. Users must obtain the
firmware from their own device/driver package and verify its SHA-256 before
installing it.

## Reference material

Third-party reference trees used during camera development
(`sp7-ipu4-camera`, `intel-camera-drivers`, `ipu4-drivers`, `refs/`) and local
ACPI/log dumps are not part of this repository. Please refer to their upstream
projects for their own licenses and history.
