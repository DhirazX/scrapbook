#!/bin/bash
# Pictures of a dev build as it draws on a Mac: pictures.sh <scrapbook.app> <folder>
set -uo pipefail
app=$1/Contents/MacOS/scrapbook
mkdir -p "$2"
to=$(cd "$2" && pwd)
data=$(mktemp -d)
trap 'rm -rf "$data"' EXIT
export QT_FORCE_STDERR_LOGGING=1 QT_QPA_PLATFORM=cocoa
w=F12,F12,F12,F12,F12,F12,F12,F12
bad=0
shot() { # name, keys, arguments
    local name=$1 keys=$2; shift 2
    SCRAPBOOK_DATA=$data SCRAPBOOK_SHOT=$to/$name.png SCRAPBOOK_KEYS=$keys perl -e 'alarm shift; exec { $ARGV[0] } @ARGV' 60 "$app" "$@" 2>&1 | tee "$data/log"
    if [ ! -s "$to/$name.png" ]; then echo "FAIL $name: no picture"; bad=1; elif grep -qvE '^[0-9-]+ [0-9:.]+ scrapbook\[' "$data/log"; then echo "FAIL $name: complaints above"; bad=1; else echo "ok   $name"; fi
}
shot page "$w,t,e,a,Return,-,Space,m,i,l,k,$w,drag:800:300:1000:420,$w" --new
shot settings "$w,Ctrl+Comma,$w,$w"
shot keys "$w,F1,$w,$w"
shot journal "$w,$w" --journal
exit $bad
