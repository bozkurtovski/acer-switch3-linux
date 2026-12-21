# Acer Switch 3 performance and memory tuning

For the 4 GB RAM / dual-core Celeron N3350 / eMMC Switch 3, the default
Fedora zram setup is already close to optimal; these settings make the chosen
trade-offs explicit and tune swap/cache behavior for the hardware.

## Zram choice

- **Codec: `lzo-rle`** — much cheaper on this CPU than zstd while still giving
  ~3x compression on the measured workload (about 860 MB swapped data
  compressed to ~273 MB). `zstd` would save some RAM but increase CPU load and
  latency during memory pressure.
- **Size: `ram` (~3.7 GiB logical)** — logical swap can hold compressed cold
  anonymous pages without touching the slow eMMC. Only the compressed data
  actually consumes RAM.
- **No disk swap/writeback** — eMMC is the bottleneck; keep swap fully in RAM.

## Sysctl tuning

`99-acer-switch3-zram.conf` sets:

| Key | Value | Reason |
|---|---|---|
| `vm.swappiness` | `100` | Prefer compressing cold anonymous pages into fast zram before dropping useful cache. |
| `vm.page-cluster` | `0` | No multi-page swap readahead; zram has no seek latency. |
| `vm.dirty_background_ratio` | `5` | Start flushing dirty pages earlier on slow eMMC. |
| `vm.dirty_ratio` | `15` | Avoid large dirty write bursts that stall the UI/disk. |

## eMMC optimization

- **Scheduler:** `mq-deadline` instead of Fedora's default `bfq` on the
  `mmcblk[0-9]` devices. BFQ is designed for rotating disks and adds CPU
  overhead on the dual-core Celeron; `mq-deadline` is lighter for eMMC/SD.
- **Read-ahead:** `256 KiB` instead of `4 MiB` for better small random reads.
  Persisted by `99-acer-switch3-emmc.rules`.

- **Mount options:** Btrfs already uses `compress=zstd:1,ssd,discard=async`
  and is mounted with `noatime` for `/`, `/home` and `/boot` to reduce eMMC
  metadata writes. Verify:

  ```bash
  findmnt -n -o TARGET,OPTIONS / /home /boot
  ```

- **TRIM:** `fstrim.timer` is enabled weekly; run `sudo fstrim -av` when
  needed. Native `discard=async` is already active on Btrfs.

- **Journal:** persistent journal capped at 50 MiB (`SystemMaxUse=50M`) via
  `99-acer-switch3-journald.conf`.

- **Swap traffic:** zram + the sysctl tuning above keeps swap in RAM, avoiding
  eMMC writes. `plocate-updatedb.timer` still scans the filesystem daily; if
  you do not use `locate`, disable it to avoid background eMMC I/O.

## Disable printer services at boot (keep packages installed)

CUPS socket/path activation starts printing services at boot even when no
printer is used. Disable them; packages remain installed and can be started on
demand:

```bash
sudo systemctl disable --now cups.path cups.socket cups.service cups-browsed.service
```

When a printer is needed:

```bash
sudo systemctl start cups.socket
# or permanently re-enable:
# sudo systemctl enable --now cups.socket cups.path
```

## Sleep battery savings

S3 deep sleep is already the active mode (`/sys/power/mem_sleep` shows
`[deep]`, the lowest-power suspend state on this tablet). To make S3 drain as
little as possible:

- `acer-switch3-sleep-power.service` runs before `sleep.target` and disables
  non-essential wake sources: both USB controllers (`RP02`/`XHC` and the USB
  devices, including the detachable keyboard), the Elan HID battery/stylus
  wake source, and AC-adapter wake. The lid switch and power button remain
  wake-capable, so opening the keyboard cover or pressing the power button
  still wakes the tablet. If you prefer keyboard wake, remove this service.
- `acer-camera-suspend.service` stops WirePlumber, the virtual camera manager
  and unloads the IPU4 camera stack before sleep, so no camera/GStreamer
  process or IPU4 power domain stays active.
- Wi-Fi wake (WoWLAN) is disabled and NetworkManager WiFi power-save is on;
  Bluetooth is rfkill soft-blocked.
- `tuned` is already on `balanced-battery`.

Verify `/proc/acpi/wakeup` after a sleep test: `RP02` and `XHC` should be
`*disabled`, while the lid switch and power button remain enabled.

## Install

```bash
sudo ./install.sh
```

This installs:

- `/etc/systemd/zram-generator.conf`
- `/etc/sysctl.d/99-acer-switch3-zram.conf`
- `/etc/udev/rules.d/99-acer-switch3-emmc.rules`
- `/etc/systemd/journald.conf.d/99-acer-switch3-journald.conf`
- `/usr/local/sbin/acer-switch3-sleep-power.sh` and
  `/etc/systemd/system/acer-switch3-sleep-power.service`
- applies sysctl/eMMC/journald settings immediately.

The zram-generator config is used at the next boot. The current zram0 already
uses the same effective settings (`lzo-rle`, RAM-sized logical swap).

Verify:

```bash
zramctl
free -h
for f in swappiness page-cluster dirty_background_ratio dirty_ratio; do
    echo "$f=$(cat /proc/sys/vm/$f)"
done
```

## Boot / session speed-ups

Applied on the Acer Switch 3 test system:

- **Disable `NetworkManager-wait-online.service`** — it blocked
  `network-online.target` for 3.8 s during boot; NetworkManager still brings
  Wi-Fi up asynchronously and desktop apps wait for connectivity themselves:

  ```bash
  sudo systemctl disable NetworkManager-wait-online.service
  ```

- **Remove unused `dkms`** — v4l2loopback is built by `akmods`, not DKMS
  (`akmod-v4l2loopback` requires `akmods`/`kmodtool` only). `dkms.service`
  cost 1.8 s on the boot critical chain:

  ```bash
  sudo dnf remove dkms
  ```

  Keep `akmods`, `kmod-v4l2loopback` and `gcc`/`make`/`kernel-devel`.

- **GRUB menu timeout** — set to `GRUB_TIMEOUT=0` and
  `GRUB_TIMEOUT_STYLE=hidden` in `/etc/default/grub`, then regenerated with
  `sudo grub2-mkconfig -o /boot/grub2/grub.cfg` (backup kept as
  `/boot/grub2/grub.cfg.bak-acer-*`). The boot menu is not shown and the
  default entry boots immediately; rescue/UEFI entries remain in the config.

- **Plymouth BGRT splash** — install `plymouth-system-theme`, which provides
  the `bgrt` theme using the firmware logo from
  `/sys/firmware/acpi/bgrt/image`, then set it and rebuild the initrd:

  ```bash
  sudo dnf install plymouth-system-theme
  sudo plymouth-set-default-theme bgrt -R
  ```

  `/etc/plymouth/plymouthd.conf` should contain `Theme=bgrt`, and the kernel
  command line keeps `rhgb quiet`.

- **KDE session:** Baloo disabled above, and Discover/Flatpak removed. The
  remaining largest startup service is `plasma-kded6`, which also rebuilds the
  KDE service cache after package changes; it should settle after the first
  login following package cleanup.

## Optional further savings (no visual changes)

Verified on the Acer Switch 3 test system:

- **Disable Baloo file indexing** (if file-content search is not needed):

  ```bash
  balooctl6 disable
  balooctl6 purge
  ```

  Frees a few dozen MB, removes the index and stops background I/O on eMMC;
  Dolphin file search becomes slower/incomplete. Re-enable with
  `balooctl6 enable`.

- **Remove Discover and Flatpak CLI** (updates are done with `dnf`):

  ```bash
  sudo dnf remove plasma-discover plasma-discover-notifier flatpak flatpak-kcm \
      PackageKit PackageKit-command-not-found PackageKit-glib
  sudo rm -rf /var/lib/flatpak /var/cache/PackageKit
  rm -rf ~/.local/share/flatpak ~/.var/app
  ```

  Notes:
  - `flatpak-libs` is required by `plasma-workspace-libs` and
    `PackageKit-Qt6` is required by `plasma-desktop`; those library packages
    must stay even though Flatpak/Discover themselves are removed.
  - Stop a left-over notifier process after removal:
    `systemctl --user stop 'app-org.kde.discover.notifier@autostart.service'`.
  - `xdg-document-portal.service` is part of `xdg-desktop-portal` and stays.

- **Other memory users**: Chromium with many tabs/renderers is usually the
  largest consumer on 4 GB; closing unused windows saves the most RAM. If KDE
  Connect is unused, disable its autostart (`kdeconnectd` ~40 MB).
- **Build dependencies**: after rebuilding the custom libcamera/Kamoso/Plasma
  applet/UPower packages, development packages can be removed again. Keep
  `akmods`, `gcc`, `make`, `kernel-devel`, `kmod-v4l2loopback`,
  `akmod-v4l2loopback` and `v4l2loopback` so the camera virtual-camera modules
  can be rebuilt on kernel updates. (`dkms` is not needed.)

## License

GPL-2.0-or-later.
