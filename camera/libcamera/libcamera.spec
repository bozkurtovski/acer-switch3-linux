Name:           libcamera
Version:        0.7.2
Release:        6.ipu4.9%{?dist}
Summary:        A library to support complex camera ISPs

License:        LGPL-2.1-or-later
URL:            http://libcamera.org/

Source0:        libcamera-v%{version}.tar.bz2
Source1:        70-libcamera.rules
Patch0:         2001-pipeline-simple-Intel-IPU4-support.patch
Patch1:         2002-ipa-simple-add-gc2355-gc5005-sensor-helpers.patch
Patch2:         2003-simple-pipeline-output-full-size.patch
Patch3:         2004-simple-ipa-gc2355-gc5005-tuning-and-properties.patch
Patch4:         2005-simple-pipeline-drop-error-frames.patch
Patch5:         2006-simple-ipa-initial-isp-params.patch
Patch6:         2007-simple-isp-unpadded-24bit-stride.patch
Patch7:         2008-simple-pipeline-skip-packed-bayer-duplicate.patch

BuildRequires:  gcc-c++
BuildRequires:  meson
BuildRequires:  ninja-build
BuildRequires:  pkgconf-pkg-config
BuildRequires:  libevent-devel
BuildRequires:  gnutls-devel
BuildRequires:  libyaml-devel
BuildRequires:  systemd-devel
BuildRequires:  python3-jinja2
BuildRequires:  python3-ply
BuildRequires:  python3-pyyaml

%global debug_package %{nil}
%define __os_install_post %{nil}

%description
libcamera is a library that deals with heavy hardware image processing
operations of complex camera devices.

%package        ipa
Summary:        ISP Image Processing Algorithm Plugins for %{name}
Requires:       %{name}%{?_isa} = %{version}-%{release}

%description    ipa
Image Processing Algorithms plugins for interfacing with device ISPs.

%package        devel
Summary:        Development package for %{name}
Requires:       %{name}%{?_isa} = %{version}-%{release}

%description    devel
Files for development with %{name}.

%package        tools
Summary:        Tools for %{name}
Requires:       %{name}%{?_isa} = %{version}-%{release}

%description    tools
Command line tools for %{name}.

%prep
%autosetup -p1 -n %{name}-v%{version}

%build
export CFLAGS="-O2 -g0 -Wno-deprecated-declarations"
export CXXFLAGS="-O2 -g0 -Wno-deprecated-declarations --param=max-devirt-targets=1"

%meson \
    -Dv4l2=disabled \
    -Dudev=enabled \
    -Dpipelines=simple \
    -Dipas=simple \
    -Dtracing=disabled \
    -Dlibdw=disabled \
    -Dlibunwind=disabled \
    -Dlc-compliance=disabled \
    -Ddocumentation=disabled \
    -Dtest=false \
    -Drpi-awb-nn=disabled \
    -Dsoftisp-gpu=disabled \
    -Dcam=enabled \
    -Db_pie=true \
    -Dcam-output-kms=disabled \
    -Dcam-output-sdl2=disabled \
    -Dcam-jpeg=disabled \
    -Dapps-output-dng=disabled \
    -Dqcam=disabled \
    -Dgstreamer=disabled \
    -Dpycamera=disabled \
    -Dandroid=disabled \
    %{nil}

nice -n 10 /usr/bin/meson compile -C %{_vpath_builddir} -j1

%install
%meson_install

mkdir -p %{buildroot}%{_udevrulesdir}/
install -D -m 644 %SOURCE1 %{buildroot}%{_udevrulesdir}/70-libcamera.rules

%files
%license COPYING.rst LICENSES/LGPL-2.1-or-later.txt
%{_libdir}/libcamera*.so.0.7
%{_libdir}/libcamera*.so.%{version}
%{_udevrulesdir}/70-libcamera.rules

%files ipa
%{_datadir}/libcamera/
%{_libdir}/libcamera/
%{_libexecdir}/libcamera/

%files devel
%{_includedir}/%{name}/
%{_libdir}/libcamera*.so
%{_libdir}/pkgconfig/libcamera-base.pc
%{_libdir}/pkgconfig/libcamera.pc

%files tools
%{_bindir}/cam
%{_bindir}/libcamera-bug-report

%changelog
* Wed Dec 23 2026 Local <local@localhost> - 0.7.2-6.ipu4.9
- Skip packed Bayer duplicate pipeline configs so advertised sizes match validated output
* Wed Dec 23 2026 Local <local@localhost> - 0.7.2-6.ipu4.8
- Use an unpadded stride for 24-bit RGB software ISP output
* Mon Dec 21 2026 Local <local@localhost> - 0.7.2-6.ipu4.7
- Drop the first IPU4 GC2355/GC5005 frames while the sensor and CSI-2 link settle
* Mon Dec 21 2026 Local <local@localhost> - 0.7.2-6.ipu4.6
- Use zero initial black level and apply the CCM on the very first software ISP frame
* Mon Dec 21 2026 Local <local@localhost> - 0.7.2-6.ipu4.5
- Apply initial AWB gains and ISP parameters before the first frame
* Mon Dec 21 2026 Local <local@localhost> - 0.7.2-6.ipu4.4
- Drop errored raw frames instead of delivering uninitialised buffers with the software ISP
* Sun Dec 20 2026 Local <local@localhost> - 0.7.2-6.ipu4.3
- Add GC2355/GC5005 simple IPA tuning files with CCM and sensor properties
* Sun Dec 20 2026 Local <local@localhost> - 0.7.2-6.ipu4.2
- Add intel-ipu4-isys simple pipeline support for Acer Switch 3 IPU4
- Expose full native software ISP output size to avoid cropped previews
