Name:           lunebar
Version:        0.3.0
Release:        1%{?dist}
Summary:        A Wayland status bar with embedded JavaScript widgets
License:        MIT
URL:            https://github.com/ankurs47/lunebar
Source0:        %{name}-%{version}.tar.gz
# cargo vendor, made by .copr/Makefile: the build has no network.
Source1:        %{name}-%{version}-vendor.tar.gz

BuildRequires:  cargo-rpm-macros >= 24
BuildRequires:  gcc
BuildRequires:  pkgconfig(gtk4) >= 4.20
BuildRequires:  pkgconfig(gtk4-layer-shell-0) >= 1.3
BuildRequires:  pkgconfig(libpulse-mainloop-glib)
BuildRequires:  pkgconfig(libsecret-1)
BuildRequires:  pkgconfig(libsoup-3.0)

Recommends:     NetworkManager
Recommends:     bluez
Recommends:     upower

%description
Lunebar is a status bar for Wayland compositors (Hyprland, Niri, Sway). Widgets,
dropdowns and data sources are JavaScript run in-process; styling is GTK CSS.

%prep
%autosetup -n %{name}-%{version} -a 1
%cargo_prep -v vendor

%build
%cargo_build

%install
install -Dpm0755 target/rpm/lunebar %{buildroot}%{_bindir}/lunebar
install -Dpm0644 data/geoclue/90-lunebar.conf %{buildroot}%{_sysconfdir}/geoclue/conf.d/90-lunebar.conf

%files
%license LICENSE
%doc README.md
%{_bindir}/lunebar
%config(noreplace) %{_sysconfdir}/geoclue/conf.d/90-lunebar.conf

%changelog
* Thu Dec 17 2026 Ankur Srivastava <ankurs47@gmail.com> - 0.1.1-1
- First release; notes at https://github.com/ankurs47/lunebar/releases

* Thu Dec 17 2026 Ankur Srivastava <ankurs47@gmail.com> - 0.1.0-1
- Initial package
