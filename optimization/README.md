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

- **Close unused browser windows**: Chromium with many tabs/renderers can use
  hundreds of MB; it is usually the largest memory consumer on 4 GB.
- **Disable Baloo file indexing if you do not use file-content search**:

  ```bash
  balooctl6 disable
  ```

  Frees a few dozen MB and reduces background I/O on eMMC; Dolphin file search
  becomes slower/incomplete. Re-enable with `balooctl6 enable`.
- **KDE Connect**: if unused, disable its autostart (`kdeconnectd` ~40 MB).
- **PackageKit/Discover daemon** (`packagekitd` ~40 MB) is only needed for
  graphical update management; `dnf` updates work without it.
- **Build dependencies**: after rebuilding the custom libcamera/Kamoso/Plasma
  applet/UPower packages, development packages can be removed again. Keep
  `akmods`, `dkms`, `gcc`, `make`, `kernel-devel` and `v4l2loopback` so the
  camera virtual-camera modules can be rebuilt on kernel updates.

## License

GPL-2.0-or-later.
