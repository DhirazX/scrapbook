#!/bin/bash
# Makes scrapbook for Windows, on Fedora: build/scrapbook-<version>-windows.zip, and the installer.
#
#   sudo dnf install mingw64-gcc-c++ mingw64-qt6-{qtbase,qtdeclarative,qtsvg,qtimageformats} zip
#   packaging/windows/package.sh [folder of NSIS]
#
# The installer needs NSIS (https://nsis.sourceforge.io): either makensis itself (dnf install
# mingw-nsis-base), or its Windows zip unpacked somewhere and wine; give that folder, the one with makensis.exe,
# or set NSIS. Tested with nsis-3.11.zip, sha256
# c7d27f780ddb6cffb4730138cd1591e841f4b7edb155856901cdf5f214394fa1. Without NSIS only the zip is made.
# EXE=<file> packs that program instead of building one, for trying things out.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=packaging/windows
root=/usr/x86_64-w64-mingw32/sys-root/mingw
nsis=${1:-${NSIS:-}}
version=$(sed -n 's/^project(scrapbook VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
name=scrapbook-$version-windows
fail() { echo "package.sh: $*" >&2; exit 1; }
[ -n "$version" ] || fail "no version in CMakeLists.txt"
grep -q "\"ProductVersion\", \"$version\"" $here/scrapbook.rc || fail "scrapbook.rc has another version than CMakeLists.txt ($version)"

if [ -z "${EXE:-}" ]; then
    cmake --preset windows > /dev/null
    cmake --build --preset windows -j"${JOBS:-3}" --target scrapbook
    EXE=build/windows-package/scrapbook.exe
fi

# Not in /tmp, which is often kept in memory: a wine of its own takes over a gigabyte.
mkdir -p build
work=$(realpath "$(mktemp -d -p "${WORK:-build}")")
trap 'rm -rf "$work"' EXIT
to=$work/scrapbook
mkdir "$to"
cp "$EXE" "$to/scrapbook.exe"

# Plugins, which nothing links to: the screen, pictures, and drawings as icons.
# No styles: Quick Controls' Basic needs none. No tls or network: the app never goes online.
for plugin in platforms/qwindows iconengines/qsvgicon \
              imageformats/{qgif,qico,qjpeg,qsvg,qtiff,qwebp}; do
    install -D "$root/lib/qt6/plugins/$plugin.dll" "$to/plugins/$plugin.dll" || fail "$plugin is missing"
done

# The QML modules in use. The file dialogs are asked for by name while running, so the scanner is told.
mkdir "$work/scan"
cp qml/*.qml "$work/scan"
echo 'import QtQuick.Dialogs
FileDialog {}' > "$work/scan/Asked.qml"
/usr/lib64/qt6/libexec/qmlimportscanner -rootPath "$work/scan" -importPath $root/lib/qt6/qml > "$work/imports.json"
python3 - "$work/imports.json" "$root/lib/qt6/qml" "$to/qml" > "$work/modules" <<'P'
import json, shutil, sys
from pathlib import Path
found, source, to = json.load(open(sys.argv[1])), Path(sys.argv[2]), Path(sys.argv[3])
styles = ("Fusion", "Imagine", "Material", "Universal", "FluentWinUI3", "Windows", "macOS", "iOS")
for module in found:
    if module["type"] != "module":
        continue
    if "path" not in module:
        if module["name"] not in ("QML", "Scrapbook"):
            sys.exit("package.sh: QML module %s is missing" % module["name"])
        continue
    path = Path(module["path"]).relative_to(source)
    if path.parts[:2] == ("QtQuick", "NativeStyle") or (path.parts[:2] == ("QtQuick", "Controls") and len(path.parts) > 2 and path.parts[2] in styles):
        continue # only Basic is used
    (to / path).mkdir(parents=True, exist_ok=True)
    for file in (source / path).iterdir():
        if file.is_file() and file.suffix not in (".qmltypes", ".a"):
            shutil.copy(file, to / path / file.name)
    print(path)
P

# Every DLL something in here asks for, and what those ask for. The rest has to be Windows' own.
system=" $(tr '\n' ' ' < $here/system-dlls.txt) "
imports() { x86_64-w64-mingw32-objdump -p "$1" | sed -n 's/^\tDLL Name: //p'; }
missing=
while :; do
    more=
    while read -r dll; do
        [ -e "$to/$dll" ] && continue
        if [ -e "$root/bin/$dll" ]; then
            cp "$root/bin/$dll" "$to/$dll"
            more=1
        elif [[ $system != *" ${dll,,} "* && ${dll,,} != api-ms-win-* && $missing != *" $dll "* ]]; then
            missing="$missing $dll "
        fi
    done < <(find "$to" -name '*.dll' -o -name '*.exe' | while read -r file; do imports "$file"; done | sort -u)
    [ -n "$more" ] || break
done
[ -z "$missing" ] || fail "not found, nor known to be part of Windows:$missing"

find "$to" \( -name '*.dll' -o -name '*.exe' \) -exec x86_64-w64-mingw32-strip --strip-unneeded {} +
printf '[Paths]\nPrefix = .\nPlugins = plugins\nQmlImports = qml\n' > "$to/qt.conf"

# Licences: ours, and those of everything packed along, by the Fedora package it came from.
mkdir "$to/licenses"
cp LICENSE "$to/licenses/scrapbook-GPL-3.0.txt"
cp src/third_party/toml++/LICENSE "$to/licenses/tomlplusplus-MIT.txt"
cp assets/fonts/*-OFL.txt "$to/licenses/"
{
    printf 'scrapbook is free software: GNU GPL, version 3 or later (scrapbook-GPL-3.0.txt).\n'
    printf 'Source: https://github.com/DhirazX/scrapbook\n\n'
    printf 'These libraries come with it, unchanged, as built by Fedora. You may replace any of them with\n'
    printf 'your own version by putting its DLL in the place of the one here. The source of each is at the\n'
    printf 'address given, and, with how it was built, in the Fedora package of that name and version:\n'
    printf 'https://src.fedoraproject.org/rpms/<package> and https://koji.fedoraproject.org\n\n'
} > "$to/licenses/README.txt"
find "$to" -name '*.dll' -printf '%f\n' | sort -u | while read -r dll; do
    find $root/bin $root/lib/qt6 -name "$dll" -print -quit
done | xargs rpm -qf --qf '%{name}\n' | sort -u > "$work/packages"
while read -r package; do
    rpm -q --qf '%{name} %{version}-%{release}\n    %{license}\n    %{url}\n' "$package" >> "$to/licenses/README.txt"
    texts=$(rpm -q --licensefiles "$package")
    # Runtime parts of GCC share the texts of the main package.
    [ -n "$texts" ] || case $package in mingw64-libgcc|mingw64-libstdc++) texts=$(rpm -q --licensefiles mingw64-gcc);; esac
    [ -n "$texts" ] || texts=$(rpm -qd "$package" | grep -iE '/(COPYING|LICENSE|readme)[^/]*$') || true # some keep them here
    [ -n "$texts" ] || texts=$(ls $here/licenses/"$package".* 2>/dev/null) || true
    [ -n "$texts" ] || fail "no licence text for $package; put it in $here/licenses"
    mkdir "$to/licenses/$package"
    # shellcheck disable=SC2086
    cp $texts "$to/licenses/$package/"
done < "$work/packages"

find "$to" -type d -empty -delete
rm -f "build/$name.zip"
(cd "$work" && zip -q -9 -r -X "$name.zip" scrapbook)
mv "$work/$name.zip" build/
echo "build/$name.zip: $(du -h "build/$name.zip" | cut -f1), unpacked $(du -sh "$to" | cut -f1)"

# ---- the installer
if [ -n "$nsis" ] && [ -e "$nsis/makensis.exe" ]; then
    command -v wine > /dev/null || fail "makensis.exe needs wine"
    # A wine of its own, with no window and away from the user's.
    export HOME="$work/home" WINEPREFIX="$work/home/wine" WINEDEBUG=-all WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d"
    export XDG_CONFIG_HOME="$HOME/config" XDG_DATA_HOME="$HOME/data" XDG_CACHE_HOME="$HOME/cache"
    unset DISPLAY WAYLAND_DISPLAY
    mkdir -p "$HOME"
    trap 'wineserver -k 2>/dev/null || true; rm -rf "$work"' EXIT
    timeout 200 wineboot -i > /dev/null 2>&1 && wineserver -w || fail "wine did not start" # quite finished, or programs fail at random
    makensis() { timeout 300 wine "$nsis/Bin/makensis.exe" "$@"; }
    path() { echo "Z:${1//\//\\}"; }
elif command -v makensis > /dev/null; then
    path() { echo "$1"; }
else
    echo "NSIS was not given and is not installed, so no installer was made (see the top of $here/package.sh)."
    exit 0
fi
# Exactly what is put there is what uninstalling takes away, and nothing else.
{
    (cd "$to" && find . -type f -printf '%P\n' | sort) | sed 's|/|\\|g; s|.*|Delete "$INSTDIR\\&"|'
    (cd "$to" && find . -mindepth 1 -type d -printf '%P\n' | sort -r) | sed 's|/|\\|g; s|.*|RMDir "$INSTDIR\\&"|'
} > "$work/remove.nsh"
cp $here/installer.nsi $here/scrapbook.ico "$work/"
makensis -V2 "-DVERSION=$version" "-DFILES=$(path "$to")" "-DOUTPUT=$(path "$work/scrapbook-setup.exe")" "-DSIZE=$(du -sk "$to" | cut -f1)" "$(path "$work/installer.nsi")" \
    > "$work/log" 2>&1 || { code=$?; cat "$work/log"; fail "NSIS ended with $code and could not make the installer"; }
grep -i 'warning [0-9]*:' "$work/log" || true
[ -s "$work/scrapbook-setup.exe" ] || fail "NSIS made no installer"
mv "$work/scrapbook-setup.exe" "build/scrapbook-$version-setup.exe"
echo "build/scrapbook-$version-setup.exe: $(du -h "build/scrapbook-$version-setup.exe" | cut -f1)"
