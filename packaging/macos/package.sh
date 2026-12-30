#!/bin/bash
# Makes scrapbook for the Mac, on a Mac: build/scrapbook-<version>-macos.dmg, for Apple and Intel ones.
#
#   packaging/macos/get_qt.sh ~/Qt-scrapbook        (or have Qt's own 6.11 build; needs 7z)
#   packaging/macos/package.sh ~/Qt-scrapbook
#
# Needs Xcode or its command line tools, CMake and Ninja. The app is signed without an Apple account,
# which Apple's chips insist on, but macOS still asks before it opens the first time.
set -euo pipefail
cd "$(dirname "$0")/../.."
here=packaging/macos
fail() { echo "package.sh: $*" >&2; exit 1; }
[ $# = 1 ] && [ -x "$1/bin/macdeployqt" ] || fail "give the folder of Qt, the one with bin/macdeployqt"
qt=$(cd "$1" && pwd)
version=$(sed -n 's/^project(scrapbook VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$version" ] || fail "no version in CMakeLists.txt"
out=build/scrapbook-$version-macos.dmg

# Without the names of the folders it was built in.
cmake --preset macos "-DCMAKE_PREFIX_PATH=$qt" "-DCMAKE_CXX_FLAGS=-ffile-prefix-map=$PWD/= -ffile-prefix-map=$qt/=" > /dev/null
cmake --build --preset macos --target scrapbook -- -k 0

mkdir -p build
work=$(mktemp -d "$PWD/build/dmg.XXXXXX")
trap 'rm -rf "$work"' EXIT
mkdir "$work/disk" "$work/asked"
app=$work/disk/scrapbook.app
ditto build/macos-package/scrapbook.app "$app"

# Qt goes inside. The file dialogs are asked for by name while running, so the scanner is told.
printf 'import QtQuick.Dialogs\nFileDialog {}\n' > "$work/asked/Asked.qml"
"$qt/bin/macdeployqt" "$app" "-qmldir=$PWD/qml" "-qmldir=$work/asked" -no-codesign -verbose=1 2>&1 | tee "$work/log"
# It also looks at the databases Qt can use, which need programs that are not here. prune.py drops them.
if grep '^ERROR' "$work/log" | grep -qvE '/lib(mimerapi|iodbc\.2|pq\.5)\.dylib'; then fail "macdeployqt could not finish"; fi
python3 $here/prune.py "$app"
[ -e "$app/Contents/Resources/qml/QtQuick/Dialogs/qmldir" ] || fail "the file dialogs are missing"

# Only what is inside may be used, not the Qt it was built with.
main=$app/Contents/MacOS/scrapbook
otool -l "$main" | awk '$1 == "cmd" { rpath = $2 == "LC_RPATH" } rpath && $1 == "path" { sub(/^ *path /, ""); sub(/ \(offset.*/, ""); print }' | sort -u > "$work/rpaths"
while read -r path; do
    case $path in @*) ;; *) install_name_tool -delete_rpath "$path" "$main" 2> /dev/null || fail "could not drop $path";; esac
done < "$work/rpaths"
grep -qx '@executable_path/../Frameworks' "$work/rpaths" || install_name_tool -add_rpath @executable_path/../Frameworks "$main" 2> /dev/null

# Licences: ours, and those of everything packed along.
to=$app/Contents/Resources/licenses
mkdir "$to"
cp LICENSE "$to/scrapbook-GPL-3.0.txt"
cp src/third_party/toml++/LICENSE "$to/tomlplusplus-MIT.txt"
cp assets/fonts/*-OFL.txt $here/licenses/* "$to/"
for part in qtbase qtdeclarative qtsvg qtimageformats; do
    cp "$qt/sbom/$part-"*[0-9].spdx "$to/" || fail "Qt has no list of what is in $part"
done
cat > "$to/README.txt" <<T
scrapbook is free software: GNU GPL, version 3 or later (scrapbook-GPL-3.0.txt).
Source: https://github.com/DhirazX/scrapbook

Qt $("$qt/bin/qtpaths" --qt-version) comes with it, unchanged, as built by the Qt Project, under the GNU LGPL, version 3
(LGPL-3.0-only.txt). You may replace it with your own version by putting its frameworks in the
place of those in Contents/Frameworks and signing the app again: codesign --force --deep -s - scrapbook.app
Its source: https://download.qt.io/official_releases/qt/
What others made and Qt contains, with who made it, is in the .spdx files; the licences are here too.
T

# Signed from the inside out, since each signature covers what is within.
find "$app/Contents" -type f \( -name '*.dylib' -o -name '*.so' \) -print0 | xargs -0 codesign --force --sign - --timestamp=none
for framework in "$app"/Contents/Frameworks/*.framework; do codesign --force --sign - --timestamp=none "$framework"; done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --deep --strict --verbose=1 "$app" || fail "the signature is not right"

oldest=$(/usr/libexec/PlistBuddy -c "Print :LSMinimumSystemVersion" "$app/Contents/Info.plist")
ln -s /Applications "$work/disk/Applications"
rm -f "$out"
# Now and then the system is still looking at the files, and says that they are busy.
for try in 1 2 3 4 5; do
    hdiutil create -quiet -volname scrapbook -srcfolder "$work/disk" -fs HFS+ -format UDZO -imagekey zlib-level=9 -ov "$work/scrapbook.dmg" && break
    [ $try -lt 5 ] || fail "the .dmg could not be made"
    sleep 5
done
mv "$work/scrapbook.dmg" "$out"
echo "$out: $(du -h "$out" | cut -f1), unpacked $(du -sh "$app" | cut -f1)"
echo "for $(lipo -archs "$main"), macOS $oldest or newer"
