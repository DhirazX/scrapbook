#!/bin/bash
# Fetches Qt's own build for the Mac, only the parts scrapbook needs, and checks that they are the ones
# known here:   packaging/macos/get_qt.sh <folder for Qt> [folder to keep the downloads in]
set -euo pipefail
to=$1 kept=${2:-$1/downloads}
version=6.11.3 build=6.11.3-0-202610220312
number=${version//./}
from=https://download.qt.io/online/qtsdkrepository/mac_x64/desktop/qt6_$number/qt6_$number/qt.qt6.$number
mkdir -p "$to" "$kept"
while read -r sum part module; do
    file=$build$module-MacOS-MacOS_15-Clang-MacOS-MacOS_15-X86_64-ARM64.7z
    ok() { [ -e "$kept/$file" ] && echo "$sum  $kept/$file" | shasum -a 256 -c - > /dev/null 2>&1; }
    ok || curl -fsSL --retry 4 -o "$kept/$file" "$from.$part/$file" < /dev/null
    ok || { echo "get_qt.sh: $file is not what it should be" >&2; exit 1; }
    7z x -y "-o$to" "$kept/$file" > /dev/null < /dev/null
done <<'P'
fb9e4a68f2d217dcea330208a79b087b3f729cc7118ff2ca40be193cf80c7606 clang_64 qtbase
fc5b473993cc148e05209de888df35b217175a3d08e2dfac856d0bb70394bb2e clang_64 qtdeclarative
ba1e3941d01b00413fa424650191324c42e989719a6ed4f41ce43de7e8fb87a7 clang_64 qtsvg
bb0d218d2661d8c56b83ff025740b42792735771ef804c4e8490ddb6d60a9420 addons.qtimageformats.clang_64 qtimageformats
P
echo "Qt $version is in $to"
