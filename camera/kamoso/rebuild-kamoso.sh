#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Rebuild Fedora's kamoso 26.12.0 with the Acer Switch 3 camera selector patch.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${ACER_CAM_BUILD_DIR:-$HOME/acer-cam-build}"
TOPDIR="$BUILD_DIR/kamoso/rpmbuild"
SRPM_DIR="$TOPDIR/SRPM_DOWNLOAD"

mkdir -p "$TOPDIR"/{SOURCES,SPECS,BUILD,RPMS,SRPMS} "$SRPM_DIR"

if [ ! -f "$TOPDIR/SOURCES/kamoso-26.12.0.tar.xz" ]; then
    (cd "$SRPM_DIR" && dnf download --source kamoso)
    rpm2cpio "$SRPM_DIR"/kamoso-*.src.rpm | (cd "$SRPM_DIR" && cpio -idm --quiet)
    cp "$SRPM_DIR"/kamoso-26.12.0.tar.xz "$TOPDIR/SOURCES/"
fi

cp "$HERE/1000-add-camera-selector.patch" "$TOPDIR/SOURCES/"
cp "$HERE/kamoso.spec" "$TOPDIR/SPECS/kamoso.spec"

rm -f "$TOPDIR"/RPMS/x86_64/kamoso-26.12.0-1.ipu4.*.rpm
nice -n 10 rpmbuild --define "_topdir $TOPDIR" -bb "$TOPDIR/SPECS/kamoso.spec"

sudo dnf -y --setopt=install_weak_deps=False upgrade \
    "$TOPDIR"/RPMS/x86_64/kamoso-26.12.0-1.ipu4.3*.rpm

echo "kamoso rebuilt and installed."
