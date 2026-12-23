#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Rebuild Fedora's libcamera 0.7.2 with Intel IPU4 simple-pipeline support.
# Builds minimal serial RPMs (core + IPA + devel + tools) and upgrades the
# installed libcamera packages. Run as a normal user (uses sudo for dnf/rpm).
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
BUILD_DIR="${ACER_CAM_BUILD_DIR:-$HOME/acer-cam-build}"
TOPDIR="$BUILD_DIR/libcamera/rpmbuild"
SRPM_DIR="$TOPDIR/SRPM_DOWNLOAD"

mkdir -p "$TOPDIR"/{SOURCES,SPECS,BUILD,RPMS,SRPMS} "$SRPM_DIR"

if [ ! -f "$TOPDIR/SOURCES/libcamera-v0.7.2.tar.bz2" ]; then
    (cd "$SRPM_DIR" && dnf download --source libcamera)
    rpm2cpio "$SRPM_DIR"/libcamera-*.src.rpm | (cd "$SRPM_DIR" && cpio -idm --quiet)
    cp "$SRPM_DIR"/libcamera-v0.7.2.tar.bz2 "$TOPDIR/SOURCES/"
fi

cp "$HERE/2001-pipeline-simple-Intel-IPU4-support.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2002-ipa-simple-add-gc2355-gc5005-sensor-helpers.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2003-simple-pipeline-output-full-size.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2004-simple-ipa-gc2355-gc5005-tuning-and-properties.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2005-simple-pipeline-drop-error-frames.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2006-simple-ipa-initial-isp-params.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2007-simple-isp-unpadded-24bit-stride.patch" "$TOPDIR/SOURCES/"
cp "$HERE/2008-simple-pipeline-skip-packed-bayer-duplicate.patch" "$TOPDIR/SOURCES/"
cp "$HERE/70-libcamera.rules" "$TOPDIR/SOURCES/"
cp "$HERE/libcamera.spec" "$TOPDIR/SPECS/libcamera.spec"

nice -n 10 rpmbuild --define "_topdir $TOPDIR" -bb "$TOPDIR/SPECS/libcamera.spec"

sudo dnf -y --setopt=install_weak_deps=False upgrade \
    "$TOPDIR"/RPMS/x86_64/libcamera-0*.rpm \
    "$TOPDIR"/RPMS/x86_64/libcamera-ipa-0*.rpm \
    "$TOPDIR"/RPMS/x86_64/libcamera-tools-0*.rpm

echo "libcamera rebuilt and installed."
