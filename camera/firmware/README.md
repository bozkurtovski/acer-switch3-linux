# IPU4 firmware

The working configuration uses the original Acer Windows IPU4 CPD firmware
image:

- target path: `firmware/ipu4_cpd_b0.bin` (installed to
  `/lib/firmware/ipu4_cpd_b0.bin`)
- size: `4628480` bytes
- SHA-256:
  `e9a9b2085adc18dd23cbabb2be701a5fff0ded465a9dbb5469e91ecc9dbad262`
- version info: `fw_pkg_date 0x20171122`, `bxtB0_IPU4 CSS3.0`

## Why is the binary not in this repository?

The firmware is part of Acer's proprietary Windows camera driver package and
is not covered by this project's GPL license. Do not redistribute it unless
you have the legal right to do so. Keep your own backup privately if needed.

## How to obtain it

1. Obtain the Acer Switch 3 camera driver package for Windows (for example
   from Acer support or the Microsoft Update Catalog; the package used during
   development was the `intel_cam_42_full.cab` IPU4 camera driver package
   containing `iacamera64.sys` and `cpd_component_signed.bin`).
2. Extract the firmware CPD image from that package using the appropriate
   Acer/Intel CPD extraction procedure for the package version.
3. Place the working image at `firmware/ipu4_cpd_b0.bin` and verify:

```bash
sha256sum firmware/ipu4_cpd_b0.bin
# must print:
# e9a9b2085adc18dd23cbabb2be701a5fff0ded465a9dbb5469e91ecc9dbad262
```

If the checksum differs, do not install it: different firmware revisions may
use a different IPU4 ABI and will not work with the legacy-ABI driver in this
repository. Some newer CPD images (for example the 2020 Joule/BXT image) have
different sizes and ABI/checksum and did not work with this setup.

`install-persistent.sh` refuses to run if `firmware/ipu4_cpd_b0.bin` is
missing or has the wrong checksum.
