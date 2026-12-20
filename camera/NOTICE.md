# Licensing and third-party notices

This project is a local integration/port of existing open-source projects and
Acer hardware support for the Acer Switch 3 (SW312-31). Different parts keep
their upstream licenses:

| Part | License | Notes |
|---|---|---|
| Original project scripts, systemd/udev/WirePlumber configs, documentation, `virtual-camera-manager.py`, `drivers/gc2355.c`, `drivers/gc5005.c` | **GPL-2.0-or-later** unless a file has a different SPDX tag | See top-level `LICENSE` (GNU GPL v2 text). |
| `ipu4-driver/` (patched `Kleist/ipu4-driver` tree, including `kernel/ipu4/*`) | **GPL-2.0-only** where marked in file SPDX headers | Derived from `Kleist/ipu4-driver`; keep the upstream copyright/license notices. |
| `libcamera/` patches (`2001`–`2004`) and spec | **LGPL-2.1-or-later** (upstream libcamera) | Patches apply to Fedora's libcamera package. |
| `kamoso/` patches and spec | Upstream Kamoso licenses (**GPL-2.0-or-later**, LGPL-2.1, GFDL-1.2-or-later) | `kamoso.spec` files the full license expression. |
| `plasma-cameraindicator/` | **GPL-2.0-or-later** | Derived from KDE Plasma's Camera Indicator applet, © Fushan Wen and contributors; metadata license is `GPL-2.0+`. |
| `firmware/ipu4_cpd_b0.bin` | **Not included / proprietary** | Original Acer Windows IPU4 firmware image. It is not covered by the GPL and is not redistributed in this repository. See `firmware/README.md`. |

## Firmware and non-free components

The Acer Windows camera driver package and its firmware (`ipu4_cpd_b0.bin`,
`cpd_component_signed.bin`, `iacamera64.sys`, etc.) are proprietary Acer/Intel
components. They are not part of this GPL project. Users must obtain the
firmware from their own device/driver package and verify its SHA-256 before
installing it.

## Reference material

Third-party reference trees used during development (`sp7-ipu4-camera`,
`intel-camera-drivers`, `ipu4-drivers`, `refs/`) and local ACPI/log dumps are
not part of the published source tree. Please refer to their upstream
projects for their own licenses and history.
