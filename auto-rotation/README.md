# Acer Switch 3 (SW312-31) Linux hardware fixes

A small collection of Linux fixes for the Acer Switch 3 (SW312-31) that are
independent of the camera stack.

## Fixes included

### Screen auto-rotation (accelerometer mount matrix)

Some Acer Switch 3 units with BIOS V1.15 report the DMI board name `Tahiti`
instead of `Tahiti_S`, which is the name used by the upstream
`60-sensor.hwdb` entry. As a result the Bosch BOSC0200 accelerometer axes are
mapped incorrectly and the desktop rotates the screen in the wrong direction
(or the wrong orientation) no matter how the tablet is held.

`udev/61-sensor-local.hwdb` adds the missing hwdb match:

```text
sensor:modalias:acpi:BOSC0200:*:dmi:*:svnAcer:*:rnTahiti:*
 ACCEL_MOUNT_MATRIX=0, -1, 0; -1, 0, 0; 0, 0, 1
```

Tested on Fedora 45 KDE (Plasma/iio-sensor-proxy) on an Acer Switch 3
(`SW312-31`) whose `/sys/class/dmi/id/board_name` is `Tahiti`.

## Install

```bash
sudo ./install.sh
```

The script installs `/etc/udev/hwdb.d/61-sensor-local.hwdb`, rebuilds the hwdb
with `systemd-hwdb update`, triggers the IIO device event and refreshes
`iio-sensor-proxy`.

## Verify

```bash
cat /sys/class/dmi/id/board_name
# Tahiti

systemd-hwdb query 'sensor:modalias:acpi:BOSC0200:*:dmi:*:svnAcer:*:rnTahiti:*'
# ACCEL_MOUNT_MATRIX=0, -1, 0; -1, 0, 0; 0, 0, 1

systemctl status iio-sensor-proxy.service
```

Then rotate the tablet and check that the desktop orientation follows the
screen direction correctly.

## Uninstall

```bash
sudo rm -f /etc/udev/hwdb.d/61-sensor-local.hwdb
sudo systemd-hwdb update
sudo udevadm trigger --action=change --sysname-match=iio:device0
sudo systemctl try-restart iio-sensor-proxy.service
```

## Related

- Camera support for the same tablet (IPU4 / GC2355 + GC5005):
  https://github.com/bozkurtovski/acer-switch3-linux/tree/main/camera

## License

GPL-2.0-or-later; see `LICENSE`.
