#!/bin/sh
# Runs the real app offscreen, presses keys, and checks the entry it leaves on disk.
app=$1
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
day=$(date +%F)

check() { # name, starting text, keys, expected text
    data=$work/$1
    mkdir -p "$data/journal/$day"
    printf '%s' "$2" > "$data/journal/$day/entry.md"
    SCRAPBOOK_DATA=$data SCRAPBOOK_SHOT=$data/shot.png SCRAPBOOK_KEYS=$3 "$app" 2> "$data/log" \
        || { echo "FAIL $1: the app exited with an error"; cat "$data/log"; return 1; }
    if grep -E 'qml|QML|TypeError|ReferenceError|runtime error' "$data/log"; then
        echo "FAIL $1: warnings above"; return 1
    fi
    got=$(cat "$data/journal/$day/entry.md")
    [ "$got" = "$4" ] || { echo "FAIL $1: got '$got', expected '$4'"; return 1; }
    echo "ok   $1"
}

run() { check "$@" || touch "$work/failed"; }
run typing          "hello" "x,y"                              "helloxy" &
run boards_ignored  "hello" "Ctrl+2,x,Ctrl+A,Backspace"        "hello" &
run back_to_journal "hello" "Ctrl+2,x,Ctrl+1,y"                "helloy" &
wait
run settings        "hello" "Ctrl+Comma,x,Backspace,Escape,y"  "helloy" &
run search_return   "hello" "Ctrl+F,h,e,l,Return,F12,F12,F12,F12,F12,F12,F12,F12,z" "zlo" &
run calendar        "hello" "Ctrl+D,x,Escape,y"                "helloy" &
wait
[ ! -e "$work/failed" ]
