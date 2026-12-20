# Phantom stylus battery (UPower) fix

The Acer Switch 3's Elan `04F3:24FE` touchscreen/stylus HID device exposes a
battery power-supply object even when no stylus battery is present:

```text
POWER_SUPPLY_NAME=hid-0018:04F3:24FE.0004-battery-7
POWER_SUPPLY_TYPE=Battery
POWER_SUPPLY_PRESENT=0
POWER_SUPPLY_SCOPE=Device
POWER_SUPPLY_CAPACITY=0
```

UPower still registers this as a tablet battery at 0% (`battery-missing-symbolic`),
which can show up as a useless second "stylus battery 0%" in desktop battery
widgets.

## Fix

UPower has no configuration option to ignore a specific power supply. The
patch in `upower/1000-upower-ignore-absent-power-supplies.patch` makes UPower
skip device-scope power supplies whose sysfs `present` attribute is `0` during
coldplug. If a device later reports a real battery, its udev change event adds
it again.

The patch has been submitted as a local Fedora package rebuild
(`upower-1.91.6-1.ipu4.1.fc45`): only the daemon behavior changes; libraries,
D-Bus API and the rest of the package stay the same.

## Build and install

Build requirements: Fedora's `libgudev1-devel`, `polkit-devel`, `meson` and
`gettext` (all other dependencies are standard desktop packages).

```bash
sudo dnf install -y libgudev1-devel polkit-devel meson gettext
./upower/rebuild-upower.sh
```

The script downloads the Fedora UPower SRPM, applies the patch, builds the
RPMs serially and upgrades `upower` + `upower-libs`.

## Verify

```bash
upower -e
# The hid-...-battery-7 entry should no longer be listed.
# BAT0 and the line power adapter must still be listed.

upower -i /org/freedesktop/UPower/devices/battery_BAT0 | head
systemctl status upower.service
```

The touchscreen and stylus input devices continue to work normally; only the
phantom battery object is hidden.

## Uninstall

```bash
sudo dnf downgrade upower upower-libs
# or reinstall Fedora's original packages:
sudo dnf install upower-1.91.6-1.fc45.x86_64 upower-libs-1.91.6-1.fc45.x86_64
```

## License

GPL-2.0-or-later; UPower is GPL-2.0-or-later and the patch keeps that license.
