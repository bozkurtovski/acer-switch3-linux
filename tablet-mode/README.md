# Dock-aware on-screen keyboard (KDE Plasma Wayland)

## Problem

The Acer Switch 3 is a detachable 2-in-1 with a Chicony `04F2:1558` keyboard
dock. KWin automatically derives `tabletMode` from the presence of touch and
pointer devices when there is no `SW_TABLET_MODE` switch, but the on-screen
keyboard visibility setting (`VirtualKeyboardMode`) is independent of that:

- `0` = `Never`
- `1` = `NonMouseInput` — KDE default; tapping a text field with the
  touchscreen opens the on-screen keyboard **even while the physical keyboard
  is attached**
- `2` = `AnyInput`

So with the default mode, touching a text field while typing on the dock shows
an unwanted on-screen keyboard. Setting the mode to `Never` permanently would
break touch-only use after detaching the keyboard.

## Fix

`acer-switch3-dock-mode.py` runs as a KDE user service and watches for the USB
keyboard dock (`04F2:1558`) in `/sys/bus/usb/devices`:

- **Dock attached** → `org.kde.kwin.VirtualKeyboard.mode = 0` (`Never`):
  tapping text fields with the touchscreen does not pop up the on-screen
  keyboard; the physical keyboard is used.
- **Dock detached** → `mode = 1` (`NonMouseInput`): tapping a text field with
  the touchscreen opens the Plasma on-screen keyboard.
- The mode is set through KWin's D-Bus interface
  (`org.kde.KWin` `/VirtualKeyboard` `org.kde.kwin.VirtualKeyboard`), which
  also persists the value in `kwinrc`; the daemon retries if KWin is not ready
  yet during login.

KWin's own `TabletModeManager` still switches `tabletMode` automatically based
on touch vs pointer devices, which is useful for other tablet-aware UI.

## Install

```bash
sudo ./install.sh
```

The script installs:

- `/usr/local/bin/acer-switch3-dock-mode.py`
- `~/.config/systemd/user/acer-switch3-dock-mode.service`
- enables and starts the user service.

Requires KDE Plasma 6 Wayland (`kwin_wayland`, `busctl`, `plasma-keyboard`).
The user is detected from `SUDO_USER` or the first regular user; set
`ACER_CAMERA_USER` to override.

## Verify

```bash
# Dock attached -> mode 0
busctl --user get-property org.kde.KWin /VirtualKeyboard org.kde.kwin.VirtualKeyboard mode

systemctl --user status acer-switch3-dock-mode.service
journalctl --user -u acer-switch3-dock-mode.service -n 20
```

With the keyboard dock attached, tap a text field on the touchscreen: the
on-screen keyboard should stay hidden. Detach the keyboard dock, wait about a
second, and tap a text field: the Plasma on-screen keyboard should appear.
Reattach the dock and the automatic keyboard should stop appearing on touch
again.

Manual keyboard opening (for example via the system-tray input-method button)
still works; the service only changes automatic visibility on touch.

## Test without detaching the dock

```bash
# Simulate the detached state manually, then restore the attached state:
busctl --user set-property org.kde.KWin /VirtualKeyboard org.kde.kwin.VirtualKeyboard mode i 1
busctl --user set-property org.kde.KWin /VirtualKeyboard org.kde.kwin.VirtualKeyboard mode i 0
```

The daemon only re-applies the mode when the dock state changes, so a manual
change stays until the next dock attach/detach event or service restart.

## Uninstall

```bash
systemctl --user disable --now acer-switch3-dock-mode.service
rm -f ~/.config/systemd/user/acer-switch3-dock-mode.service
rm -f /usr/local/bin/acer-switch3-dock-mode.py
systemctl --user daemon-reload
busctl --user set-property org.kde.KWin /VirtualKeyboard org.kde.kwin.VirtualKeyboard mode i 1
```

## License

GPL-2.0-or-later.
