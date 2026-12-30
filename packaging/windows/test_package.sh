#!/bin/bash
# Tries what package.sh made, in a wine of its own that shows nothing and knows nothing of the user's:
#   packaging/windows/test_package.sh [folder to work in]
# Wine is not Windows: this proves that nothing is missing, and that installing leaves pages alone.
set -uo pipefail
cd "$(dirname "$0")/../.."
version=$(sed -n 's/^project(scrapbook VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
zip=$PWD/build/scrapbook-$version-windows.zip setup=$PWD/build/scrapbook-$version-setup.exe
qt=/usr/x86_64-w64-mingw32/sys-root/mingw/lib/qt6/plugins
work=$(realpath "$(mktemp -d -p "${1:-build}")") # not in /tmp, which may be in memory
mkdir -p "$work/home"
export HOME=$work/home WINEPREFIX=$work/home/wine WINEDEBUG=-all WINEDLLOVERRIDES="winemenubuilder.exe=d;mscoree=d;mshtml=d"
export XDG_CONFIG_HOME=$HOME/config XDG_DATA_HOME=$HOME/data XDG_CACHE_HOME=$HOME/cache XDG_RUNTIME_DIR=$HOME/run
# Without a screen Qt loads the whole interface here but never shows a frame, so drawing is not tried.
export QT_QPA_PLATFORM=offscreen QT_FORCE_STDERR_LOGGING=1
unset DISPLAY WAYLAND_DISPLAY WINEPATH
mkdir -m 700 "$XDG_RUNTIME_DIR"
trap 'wineserver -k; rm -rf "$work"' EXIT
bad=0
is() { if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: got '$2', expected '$3'"; bad=1; fi; }
run() { timeout "${T:-90}" wine "$@" > "$work/out" 2>&1; }
starts() { # name, folder: loads its interface without complaints, and is still running when stopped
    cp "$qt/platforms/qoffscreen.dll" "$2/plugins/platforms/" # not in the package: nobody needs it
    T=12 SCRAPBOOK_TIMING=1 run "$2/scrapbook.exe"; local code=$?
    rm "$2/plugins/platforms/qoffscreen.dll"
    is "$1" "$code $(grep -c 'interface loaded' "$work/out")" "124 1"
    is "$1, no complaints" "$(grep -vE 'MESA|pci id|^\[timing\]' "$work/out" | tr -d '\r')" ""
    wineserver -k; wineserver -w
}
T=200 run wineboot -i && wineserver -w || { echo "FAIL wine did not start"; cat "$work/out"; exit 1; }
user=$(find "$WINEPREFIX/drive_c/users" -mindepth 1 -maxdepth 1 -type d ! -name Public | head -n 1)
app=$user/AppData/Local/Programs/scrapbook
[ -n "$user" ] || { echo "FAIL no wine"; exit 1; }
link=$(find "$user" -type d -path '*Start Menu/Programs' | head -n 1)/scrapbook.lnk
desk=$user/Desktop/scrapbook.lnk
key='HKCU\Software\Microsoft\Windows\CurrentVersion\Uninstall\scrapbook'
listed() { run reg query "$key" /v DisplayVersion && grep -o '[0-9.]*[0-9]' "$work/out" | tail -n 1; }

# The zip, wherever it is put.
mkdir "$work/some folder é"; unzip -q "$zip" -d "$work/some folder é"
is no_test_parts_inside "$(unzip -l "$zip" | grep -c 'offscreen')" 0
starts the_zip_starts "$work/some folder é/scrapbook"

# A fake person's pages and settings, which nothing below may change. The app that starts is told to
# keep its own elsewhere.
for place in "$user/Scrapbook/boards/a.json" "$user/Scrapbook/journal/2026-01-02/entry.md" "$user/AppData/Roaming/scrapbook/settings.ini" \
             "$user/AppData/Roaming/scrapbook/config.toml" "$user/AppData/Local/scrapbook/settings.ini" "$user/.config/scrapbook/settings.ini"; do
    mkdir -p "$(dirname "$place")"; echo "mine: $place" > "$place"
done
sums() { find "$user/Scrapbook" "$user/AppData/Roaming/scrapbook" "$user/AppData/Local/scrapbook" "$user/.config" -type f ! -name "*.lock" -exec sha256sum {} + | sort | sed "s|$user/||"; } # the lock is the app's, for one window at a time
before=$(sums)
export SCRAPBOOK_DATA=$work/testdata

run "$setup" /S; is installs "$? $([ -e "$app/scrapbook.exe" ] && [ -e "$link" ] && echo there) $(listed)" "0 there $version"
is no_desktop_icon_unasked "$([ -e "$desk" ] && echo there)" ""
starts the_installed_one_starts "$app"
is all_files_are_there "$(cd "$app" && find . -type f ! -name uninstall.exe | sort | cksum)" "$(cd "$work/some folder é/scrapbook" && find . -type f | sort | cksum)"

# Over an older version: what that no longer has goes, what others put there and the icon stay.
echo x > "$app/theirs.txt"; cp "$link" "$desk"; echo old > "$app/LICENSE-old"; echo x > "$app/Qt6Core.dll"
run "$setup" /S; is installs_again "$? $(cat "$app/theirs.txt") $([ -e "$desk" ] && echo icon) $(stat -c %s "$app/Qt6Core.dll")" "0 x icon $(stat -c %s "$work/some folder é/scrapbook/Qt6Core.dll")"
starts and_starts_again "$app"

# Not while it is open. Without SCRAPBOOK_TIMING it stays open.
cp "$qt/platforms/qoffscreen.dll" "$app/plugins/platforms/"
timeout 100 wine "$app/scrapbook.exe" > "$work/open" 2>&1 & 
sleep 8
sum=$(cd "$app" && find . -type f -exec cksum {} + | sort | cksum)
run "$setup" /S; is refuses_while_open "$?" 2
run "$app/uninstall.exe" /S "_?=$(winepath -w "$app" 2>/dev/null)"; is so_does_uninstalling "$?" 2
is and_changes_nothing "$(cd "$app" && find . -type f -exec cksum {} + | sort | cksum)" "$sum"
run taskkill /F /IM scrapbook.exe; wait %1 2>/dev/null
rm "$app/plugins/platforms/qoffscreen.dll"

run "$app/uninstall.exe" /S # goes on by itself from a copy elsewhere
for _ in $(seq 40); do [ -e "$app/uninstall.exe" ] || break; sleep 0.5; done; sleep 1
is uninstalls "$(cd "$app" && find . -type f | sort | tr '\n' ' ')$([ -e "$link" ] || [ -e "$desk" ] && echo shortcut)$(listed)" "./LICENSE-old ./theirs.txt "
is pages_and_settings_are_untouched "$(sums | wc -l) $(sums | cksum)" "$(wc -l <<< "$before") $(cksum <<< "$before")"
exit $bad
