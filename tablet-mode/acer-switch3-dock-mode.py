#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Dock-aware on-screen keyboard mode for the Acer Switch 3 on KDE Plasma Wayland.

KWin's VirtualKeyboard visibility mode is:
  0 = Never, 1 = NonMouseInput, 2 = AnyInput

In mode 1 (KDE default) tapping a text field with the touchscreen opens the
on-screen keyboard even while the detachable keyboard is attached. This daemon
keeps the keyboard dock (Chicony 04f2:1558) attached/detached state mapped to:
  attached  -> mode 0 (Never: do not auto-open OSK on touch)
  detached  -> mode 1 (NonMouseInput: tapping a text field with touch opens OSK)
"""

import argparse
import glob
import os
import signal
import subprocess
import sys
import time

DOCK_VENDOR = "04f2"
DOCK_PRODUCT = "1558"
MODE_ATTACHED = 0      # KWin VirtualKeyboardVisibility::Never
MODE_DETACHED = 1      # KWin VirtualKeyboardVisibility::NonMouseInput

BUSCTL = [
    "busctl", "--user", "set-property",
    "org.kde.KWin", "/VirtualKeyboard",
    "org.kde.kwin.VirtualKeyboard", "mode", "i",
]

running = True


def log(message):
    print(f"acer-switch3-dock-mode: {message}", flush=True)


def dock_present():
    """Return True when the detachable Chicony ACER Keyboard dock is present."""
    for vendor_file in glob.glob("/sys/bus/usb/devices/*/idVendor"):
        try:
            with open(vendor_file, encoding="ascii") as f:
                vendor = f.read().strip().lower()
            if vendor != DOCK_VENDOR:
                continue
            product_file = os.path.join(os.path.dirname(vendor_file), "idProduct")
            with open(product_file, encoding="ascii") as f:
                product = f.read().strip().lower()
            if product == DOCK_PRODUCT:
                return True
        except OSError:
            continue
    return False


def desired_mode(present):
    return MODE_ATTACHED if present else MODE_DETACHED


def set_kwin_mode(mode):
    try:
        result = subprocess.run(
            BUSCTL + [str(mode)],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
            timeout=3,
        )
        if result.returncode != 0:
            return False, (result.stderr or "").strip()
        return True, ""
    except (OSError, subprocess.SubprocessError) as exc:
        return False, str(exc)


def apply_mode(mode, present, quiet=False):
    ok, error = set_kwin_mode(mode)
    if ok:
        if not quiet:
            state = "attached" if present else "detached"
            label = "Never (no auto OSK on touch)" if mode == MODE_ATTACHED else "NonMouseInput (OSK on touch text field)"
            log(f"keyboard dock {state}: KWin VirtualKeyboard mode={mode} ({label})")
        return True
    if not quiet:
        log(f"could not set KWin VirtualKeyboard mode={mode}: {error}")
    return False


def main():
    global running

    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--once", action="store_true",
                        help="apply the mode for the current dock state and exit")
    parser.add_argument("--interval", type=float, default=1.0,
                        help="dock polling interval in seconds (default: 1)")
    args = parser.parse_args()

    present = dock_present()
    mode = desired_mode(present)
    if args.once:
        if apply_mode(mode, present):
            return 0
        return 1

    def stop(_signum, _frame):
        global running
        running = False

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)

    # Apply immediately, then only on dock state changes. If KWin is not
    # ready yet (early login), keep retrying until the property is accepted.
    applied_mode = None
    last_present = None
    retry_logged = False

    while running:
        present = dock_present()
        mode = desired_mode(present)
        if present != last_present or applied_mode != mode:
            if apply_mode(mode, present, quiet=retry_logged and present == last_present):
                applied_mode = mode
                last_present = present
                retry_logged = False
            else:
                retry_logged = True
                last_present = present
                time.sleep(2.0)
                continue
        time.sleep(max(0.1, args.interval))

    return 0


if __name__ == "__main__":
    sys.exit(main())
