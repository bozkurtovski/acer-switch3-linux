Name:    kamoso
Summary: Application for taking pictures and videos from a webcam
Version: 26.12.0
Release: 1.ipu4.3%{?dist}

License: GFDL-1.2-or-later AND GPL-2.0-or-later AND LGPL-2.1-only AND LGPL-2.1-or-later
URL:     https://userbase.kde.org/Kamoso

Source0: kamoso-%{version}.tar.xz
Patch0:  1000-add-camera-selector.patch

BuildRequires:  boost-devel
BuildRequires:  desktop-file-utils
BuildRequires:  extra-cmake-modules
BuildRequires:  gettext
BuildRequires:  kf6-rpm-macros
BuildRequires:  pkgconfig(libudev)
BuildRequires:  pkgconfig(gstreamer-1.0)
BuildRequires:  pkgconfig(gstreamer-base-1.0)
BuildRequires:  pkgconfig(gstreamer-video-1.0)
BuildRequires:  cmake(Qt6Core)
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Widgets)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(KF6Config)
BuildRequires:  cmake(KF6DocTools)
BuildRequires:  cmake(KF6KIO)
BuildRequires:  cmake(KF6I18n)
BuildRequires:  cmake(KF6Purpose)
BuildRequires:  cmake(KF6Notifications)
BuildRequires:  cmake(KF6Kirigami)
BuildRequires:  cmake(KF6KirigamiAddons)
BuildRequires:  make

Requires: kf6-purpose%{?_isa}
Requires: kf6-kirigami%{?_isa}
Requires: qt6-qtdeclarative%{?_isa}

%description
Kamoso is an application to take pictures and videos out of your webcam.

%prep
%autosetup -p1

%build
%cmake_kf6 \
  -DBUILD_TESTING:BOOL=OFF -Wno-dev

nice -n 10 cmake --build %{_vpath_builddir} -j1

%install
%cmake_install
%find_lang kamoso --with-html

%files -f kamoso.lang
%doc AUTHORS
%license LICENSES/*
%{_kf6_metainfodir}/org.kde.kamoso.appdata.xml
%{_kf6_datadir}/applications/org.kde.kamoso.desktop
%{_kf6_bindir}/kamoso
%{_kf6_datadir}/icons/hicolor/*/apps/kamoso.*
%{_kf6_datadir}/icons/hicolor/*/actions/*
%{_kf6_datadir}/knotifications6/%{name}*

%changelog
* Sun Dec 20 2026 Local <local@localhost> - 26.12.0-1.ipu4.3
- Rebuild the camerabin pipeline when switching cameras to avoid frozen preview
* Sun Dec 20 2026 Local <local@localhost> - 26.12.0-1.ipu4.2
- Add camera selector and toolbar switch action for Acer Switch 3
- Use stable PipeWire object path as saved device identifier
