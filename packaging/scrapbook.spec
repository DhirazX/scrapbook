# How Fedora builds and installs scrapbook. packaging/make_srpm.sh packs this with the source.
Name:           scrapbook
Version:        0.1.0
Release:        1%{?dist}
Summary:        Pages with notes and a whiteboard, and a journal

# The app is GPL; the bundled fonts are OFL, and toml++ is MIT.
License:        GPL-3.0-or-later AND OFL-1.1 AND MIT
URL:            https://github.com/DhirazX/scrapbook
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  cmake >= 3.24
BuildRequires:  desktop-file-utils
BuildRequires:  gcc-c++
BuildRequires:  ninja-build
BuildRequires:  cmake(Qt6Concurrent) >= 6.11
BuildRequires:  cmake(Qt6Gui)
BuildRequires:  cmake(Qt6Network)
BuildRequires:  cmake(Qt6Qml)
BuildRequires:  cmake(Qt6Quick)
BuildRequires:  cmake(Qt6QuickControls2)
BuildRequires:  cmake(Qt6Test)
BuildRequires:  qt6-qtsvg

# Libraries are found by rpm itself; these are only loaded while running.
Requires:       hicolor-icon-theme
Requires:       qt6-qtsvg%{?_isa}
Recommends:     qt6-qtimageformats%{?_isa}
Provides:       bundled(tomlplusplus) = 3.4.0

%description
A small, offline app for thinking. A page has notes on the left and a sketchy
whiteboard on the right; the journal has one page per day. Everything saves by
itself, to plain files in ~/Scrapbook.

%prep
%autosetup

%build
%cmake -G Ninja -DSCRAPBOOK_REAL_DATA=ON
%cmake_build

%install
%cmake_install

%check
desktop-file-validate %{buildroot}%{_datadir}/applications/scrapbook.desktop
# Away from the files of whoever builds this.
export HOME=$(mktemp -d)
export XDG_CONFIG_HOME=$HOME/config XDG_DATA_HOME=$HOME/data
%ctest

%files
%license %{_licensedir}/%{name}/
%doc README.md
%{_bindir}/scrapbook
%{_datadir}/applications/scrapbook.desktop
%{_datadir}/icons/hicolor/scalable/apps/scrapbook.svg
