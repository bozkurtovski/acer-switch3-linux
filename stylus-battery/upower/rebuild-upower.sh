#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Rebuild Fedora's upower with the phantom stylus battery fix and install it.
# Run as a normal user (uses sudo for dnf/rpm).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${ACER_SWITCH3_BUILD_DIR:-$HOME/acer-switch3-build}"
TOPDIR="$BUILD_DIR/upower/rpmbuild"
SRPM_DIR="$TOPDIR/SRPM_DOWNLOAD"

mkdir -p "$TOPDIR"/{SOURCES,SPECS,BUILD,RPMS,SRPMS} "$SRPM_DIR"

if [ ! -f "$TOPDIR/SOURCES/upower-v1.91.6.tar.bz2" ]; then
    (cd "$SRPM_DIR" && dnf download --source upower)
    rpm2cpio "$SRPM_DIR"/upower-*.src.rpm | (cd "$SRPM_DIR" && cpio -idm --quiet)
    cp "$SRPM_DIR"/upower-v1.91.6.tar.bz2 "$TOPDIR/SOURCES/"
fi

cp "$HERE/1000-upower-ignore-absent-power-supplies.patch" "$TOPDIR/SOURCES/"
cp "$HERE/upower.spec" "$TOPDIR/SPECS/upower.spec"

rm -f "$TOPDIR"/RPMS/x86_64/upower-1.91.6-1.ipu4.*.rpm
nice -n 10 rpmbuild --define "_topdir $TOPDIR" -bb "$TOPDIR/SPECS/upower.spec"

sudo dnf -y --setopt=install_weak_deps=False upgrade \
    "$TOPDIR"/RPMS/x86_64/upower-1.91.6-1.ipu4.1*.rpm \
    "$TOPDIR"/RPMS/x86_64/upower-libs-1.91.6-1.ipu4.1*.rpm
sudo systemctl try-restart upower.service

echo "UPower rebuilt and installed."
