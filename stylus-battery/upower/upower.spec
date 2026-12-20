Name:           upower
Version:        1.91.6
Release:        1.ipu4.1%{?dist}
Summary:        Power Management Service
License:        GPL-2.0-or-later
URL:            https://upower.freedesktop.org/
Source0:        upower-v%{version}.tar.bz2
Patch0:         1000-upower-ignore-absent-power-supplies.patch

BuildRequires:  meson
BuildRequires:  gettext
BuildRequires:  libgudev1-devel
BuildRequires:  glib2-devel >= 2.6.0
BuildRequires:  polkit-devel
BuildRequires:  systemd
BuildRequires:  systemd-devel

Requires:       %{name}-libs%{?_isa} = %{version}-%{release}
Requires:       udev

%global debug_package %{nil}
%define __os_install_post %{nil}

%description
UPower (formerly DeviceKit-power) provides a daemon, API and command
line tools for managing power devices attached to the system.

%package libs
Summary:        Client libraries for UPower
Requires:       gobject-introspection
Conflicts:      %{name} < 0.99.20-4

%description libs
Client libraries for UPower.

%package devel
Summary:        Headers and libraries for UPower
Requires:       %{name}-libs%{?_isa} = %{version}-%{release}

%description devel
Development files for UPower.

%prep
%autosetup -n %{name}-v%{version} -p1

%build
%meson \
    -Didevice=disabled \
    -Dman=false \
    -Dgtk-doc=false \
    -Dintrospection=disabled \
    -Dinstalled_tests=false \
    %{nil}
nice -n 10 /usr/bin/meson compile -C %{_vpath_builddir} -j1

%install
%meson_install
%find_lang upower

%post
%systemd_post upower.service

%preun
%systemd_preun upower.service

%postun
%systemd_postun_with_restart upower.service

%files -f upower.lang
%license COPYING
%doc NEWS AUTHORS HACKING.md README.md
%{_datadir}/dbus-1/system.d/*.conf
%{_udevrulesdir}/*.rules
%{_udevhwdbdir}/*.hwdb
%ghost %dir %{_localstatedir}/lib/upower
%dir %{_sysconfdir}/UPower
%config %{_sysconfdir}/UPower/UPower.conf
%{_sysconfdir}/UPower/UPower.conf.d/README.md
%{_bindir}/upower
%{_libexecdir}/upowerd
%{_datadir}/dbus-1/system-services/*.service
%{_unitdir}/*.service
%{_datadir}/polkit-1/actions/org.freedesktop.upower.policy
%{_datadir}/polkit-1/rules.d/org.freedesktop.upower.rules
%{_datadir}/zsh/site-functions/_upower

%files libs
%license COPYING
%{_libdir}/libupower-glib.so.3*

%files devel
%{_datadir}/dbus-1/interfaces/*.xml
%{_libdir}/libupower-glib.so
%{_libdir}/pkgconfig/*.pc
%dir %{_includedir}/libupower-glib
%{_includedir}/libupower-glib/up-*.h
%{_includedir}/libupower-glib/upower.h

%changelog
* Sun Dec 20 2026 Local <local@localhost> - 1.91.6-1.ipu4.1
- Ignore device-scope power supplies that report present=0 (Acer Switch 3
  Elan stylus phantom 0% battery)
