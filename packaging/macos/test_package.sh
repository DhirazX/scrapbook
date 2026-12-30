#!/bin/bash
# Tries what package.sh made, on a Mac, away from the user's own pages:
#   packaging/macos/test_package.sh [folder for pictures]
set -uo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^project(scrapbook VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
dmg=$PWD/build/scrapbook-$version-macos.dmg
pictures=${1:-}
[ -z "$pictures" ] || { mkdir -p "$pictures"; pictures=$(cd "$pictures" && pwd); }
work=$(mktemp -d "$PWD/build/try.XXXXXX")
trap 'hdiutil detach -quiet "$work/disk" 2>/dev/null; rm -rf "$work"' EXIT
bad=0
# What macOS itself logs is not a complaint of ours: "2026-01-02 03:04:05.678 scrapbook[12:34] ..."
ours() { grep -vE '^[0-9-]+ [0-9:.]+ scrapbook\[|^\[timing\]'; }
is() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: got '$2', expected '$3'"; bad=1; fi; }
limit() { perl -e 'alarm shift; exec { $ARGV[0] } @ARGV or exit 127' "$@"; } # macOS has no timeout

mkdir "$work/disk"
hdiutil attach -quiet -nobrowse -readonly -mountpoint "$work/disk" "$dmg"; is opens "$?" 0
is what_is_on_it "$(find "$work/disk" -mindepth 1 -maxdepth 1 ! -name '.*' -exec basename {} \; | sort | tr '\n' ' ')$(readlink "$work/disk/Applications")" "Applications scrapbook.app /Applications"
mkdir "$work/some folder"
app="$work/some folder/scrapbook.app"
ditto "$work/disk/scrapbook.app" "$app"
hdiutil detach -quiet "$work/disk"

codesign --verify --deep --strict "$app"; is signed "$?" 0
info() { /usr/libexec/PlistBuddy -c "Print :$1" "$app/Contents/Info.plist"; }
is about "$(info CFBundleIdentifier) $(info CFBundleShortVersionString) $(info LSMinimumSystemVersion)" "io.github.dhirazx.scrapbook $version 13.0"
is icon "$([ -s "$app/Contents/Resources/$(info CFBundleIconFile).icns" ] && echo there)" there

# Every program and library: for both kinds of Mac, and asking only for what is inside or part of macOS.
find "$app/Contents" -type f \( -perm -u+x -o -name '*.dylib' \) -print0 | while IFS= read -r -d '' file; do
    file -b "$file" | grep -q Mach-O && echo "$file"
done > "$work/binaries"
while read -r file; do
    short=${file#"$app"/}
    lipo "$file" -verify_arch arm64 x86_64 || echo "$short is for one kind of Mac only"
    otool -L "$file" | sed -n 's/^[[:space:]]\(.*\) (compat.*/\1/p' | sort -u | while read -r library; do
        case $library in
            /System/*|/usr/lib/*) ;;
            @rpath/*) [ -e "$app/Contents/Frameworks/${library#@rpath/}" ] || [ "$(basename "$library")" = "$(basename "$file")" ] || echo "$short: $library is missing";;
            @executable_path/*) [ -e "$app/Contents/MacOS/${library#@executable_path/}" ] || echo "$short: $library is missing";;
            @loader_path/*) [ -e "$(dirname "$file")/${library#@loader_path/}" ] || echo "$short: $library is missing";;
            *) [ "$(basename "$library")" = "$(basename "$file")" ] || echo "$short: $library is outside";;
        esac
    done
    otool -l "$file" | grep -A2 LC_RPATH | sed -n 's/^ *path \(\/.*\) (offset.*/\1/p' | sort -u | sed "s|^|$short looks in |"
done < "$work/binaries" > "$work/wrong"
is every_library_is_inside "$(cat "$work/wrong")" ""
is enough_of_them "$([ "$(wc -l < "$work/binaries")" -gt 15 ] && echo yes)" yes
is no_private_paths "$(strings -a "$app/Contents/MacOS/scrapbook" | grep -F "$HOME/" | sort -u | head -n 3)" ""

export QT_FORCE_STDERR_LOGGING=1 SCRAPBOOK_DATA=$work/data
unset QT_PLUGIN_PATH QML_IMPORT_PATH QML2_IMPORT_PATH QT_QPA_PLATFORM DYLD_LIBRARY_PATH DYLD_FRAMEWORK_PATH
# Shows its first picture, says nothing but how long that took, and ends well.
starts() { # name, command
    local name=$1; shift
    SCRAPBOOK_TIMING=exit limit 90 "$@" > "$work/out" 2>&1; local code=$?
    is "$name" "$code $(grep -c 'first frame' "$work/out")" "0 1"
    is "$name, no complaints" "$(ours < "$work/out")" ""
    grep 'first frame' "$work/out"
}
main=$app/Contents/MacOS/scrapbook
starts it_starts "$main"
starts and_again "$main"
if [ "$(uname -m)" = arm64 ]; then
    if arch -x86_64 /usr/bin/true 2> /dev/null; then starts as_on_an_intel_mac arch -x86_64 "$main"; else echo "skip as_on_an_intel_mac: this Mac has no Rosetta"; fi
fi

# As a double click opens it, and long enough for a picture of the screen.
open -n --env "SCRAPBOOK_DATA=$work/data" --env QT_FORCE_STDERR_LOGGING=1 --stderr "$work/open" "$app"; is opens_like_a_double_click "$?" 0
sleep 8
pid=$(pgrep -f "$main" | head -n 1)
is and_stays_open "$([ -n "$pid" ] && echo yes)" yes
is and_has_no_complaints "$(cat "$work/open" 2> /dev/null | ours)" ""
if [ -n "$pictures" ]; then limit 20 screencapture -x "$pictures/package.png" || echo "skip picture: the screen may not be looked at"; fi
[ -z "$pid" ] || kill "$pid"
exit $bad
