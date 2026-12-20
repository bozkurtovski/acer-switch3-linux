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

## Install

```bash
sudo ./install.sh
```

This installs:

- `/etc/systemd/zram-generator.conf`
- `/etc/sysctl.d/99-acer-switch3-zram.conf`
- applies sysctl immediately.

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
  `akmods`, `dkms`, `gcc`, `make`, `kernel-devel` and `v4l2loopback` so the
  camera virtual-camera modules can be rebuilt on kernel updates.

## License

GPL-2.0-or-later.
