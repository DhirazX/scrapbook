#!/bin/sh
# Runs the real app offscreen, presses keys, and checks the entry it leaves on disk.
app=$1
export QT_FORCE_STDERR_LOGGING=1 # Fedora otherwise sends warnings to the journal, unseen
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
day=$(date +%F)

check() { # name, starting text, keys, expected text
    data=$work/$1
    mkdir -p "$data/journal/$day"
    printf '%s' "$2" > "$data/journal/$day/entry.md"
    SCRAPBOOK_DATA=$data SCRAPBOOK_SHOT=$data/shot.png SCRAPBOOK_KEYS=$3 "$app" --journal 2> "$data/log" \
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
run pages_ignored   "hello" "Ctrl+1,x,Ctrl+A,Backspace"        "hello" &
run back_to_journal "hello" "Ctrl+1,x,Ctrl+2,y"                "helloy" &
wait
run settings        "hello" "Ctrl+Comma,x,Backspace,Escape,y"  "helloy" &
run search_return   "hello" "Ctrl+F,h,e,l,Return,F12,F12,F12,F12,F12,F12,F12,F12,z" "zlo" &
run calendar_back   "hello" "Ctrl+D,F12,F12,Return,F12,F12,y"  "helloy" &
run shortcuts       "hello" "F1,x,Escape,y"                    "helloy" &
run no_tomorrow     "hello" "Alt+Right,y"                      "helloy" &
wait

# Runs the app once more in an existing folder: name, keys, arguments.
again() {
    data=$work/$1; keys=$2; shift 2
    mkdir -p "$data"
    SCRAPBOOK_DATA=$data SCRAPBOOK_SHOT=$data/shot.png SCRAPBOOK_KEYS=$keys "$app" "$@" 2> "$data/log" \
        || { echo "FAIL $data: exited with an error"; cat "$data/log"; touch "$work/failed"; }
    if grep -E 'qml|QML|TypeError|ReferenceError|runtime error' "$data/log"; then
        echo "FAIL $data: warnings above"; touch "$work/failed"
    fi
}
notes() { cat "$work/$1"/boards/*.json 2>/dev/null | sed -n 's/^  "notes": "\(.*\)",$/\1/p' | sed 's/^# [^\\]*\\n//'; }
boards() { find "$work/$1/boards" -name '*.json' 2>/dev/null | wc -l; }
elements() { cat "$work/$1"/boards/*.json 2>/dev/null | grep -o '"seed"\|"type": *"[a-z]*"' | grep -c type; }
expect() { # name, got, wanted
    if [ "$2" = "$3" ]; then echo "ok   $1"; else echo "FAIL $1: got '$2', expected '$3'"; touch "$work/failed"; fi
}

(   # A quick board: draw, close, and it is there again next time, without being asked for.
    again quick "drag:600:300:800:420,F12,r,drag:860:300:1000:420" --board
    expect quick_board_saved "$(boards quick) $(elements quick)" "1 2"
    again quick "drag:600:500:800:560"
    expect reopens_last_board "$(boards quick) $(elements quick)" "1 3"
    again quick "drag:600:500:800:560" --board
    expect quick_means_blank "$(boards quick)" "2" ) &
(   # Looking at a blank board leaves nothing behind.
    again blank "F12,F12" --board
    expect blank_not_saved "$(boards blank)" "0" ) &
(   # Opening settings while typing must not send keys to the board.
    again popup "click:707:760,click:700:300,h,i,Ctrl+Comma,F12,F12,Backspace,F12" --board
    expect popup_keeps_text "$(grep -c '"text":"hi"' "$work"/popup/boards/*.json)" "1" ) &
(   # Killed in the middle of typing on a board.
    mkdir -p "$work/kill"
    SCRAPBOOK_DATA=$work/kill SCRAPBOOK_SHOT=$work/kill/x.png \
        SCRAPBOOK_KEYS="click:707:760,click:700:300,h,i,$(printf 'F12,%.0s' $(seq 120))" "$app" --board 2> /dev/null & pid=$!
    sleep 5; kill -9 $pid; wait $pid 2> /dev/null
    expect typing_survives_a_kill "$(cat "$work"/kill/boards/*.json | grep -c '"text":"hi"')" "1" ) &
wait
(   # A second launch reaches the window that is already open.
    again second "$(printf 'F12,%.0s' $(seq 80))drag:600:300:800:420" &
    sleep 3
    SCRAPBOOK_DATA=$work/second "$app" --board 2> /dev/null
    wait
    expect second_launch_opens_board "$(boards second) $(elements second)" "1 1" ) &
(   # And closes a popup that is in the way: x is written, then Ctrl+2 works again.
    again popped "a,Ctrl+F,$(printf 'F12,%.0s' $(seq 80))x,F12,Ctrl+2,F12,y" &
    sleep 3
    SCRAPBOOK_DATA=$work/popped "$app" --new 2> /dev/null
    wait
    expect second_launch_closes_popup "$(notes popped | sort | tr '\n' ' ')$(cat "$work/popped/journal/$day/entry.md")" "a x y" ) &
(   # Undo reaches the file too.
    again undo "drag:600:300:800:420,F12,drag:600:400:800:520,F12,Ctrl+Z" --board
    expect undo_saved "$(boards undo) $(elements undo)" "1 1" ) &
(   # Words on the left and a drawing on the right are one page, there again next time.
    again both "a,b,drag:600:300:800:420,F12,click:200:300,c" --board
    expect notes_beside_drawing "$(boards both) $(elements both) $(notes both)" "1 1 abc"
    again both "F12,d"
    expect notes_continue "$(boards both) $(notes both)" "1 abcd" ) &
wait
(   # Pointing at the bar between them must not move it: drawing right beside it still draws.
    again hover "move:480:400:497:400,move:497:400:900:400,drag:600:300:700:420" --board
    expect bar_ignores_pointing "$(elements hover) $(grep -c notesShare "$work/hover/settings.ini")" "1 0" ) &
(   # Dragging does.
    again dragbar "drag:497:400:744:400,F12,a" --board
    expect bar_can_be_dragged "$(grep -o 'notesShare=0.[0-9]' "$work/dragbar/settings.ini") $(notes dragbar)" "notesShare=0.5 a" ) &
(   # Hidden writing gets no keys, and leaves its place to the drawing; then it is back.
    f=F12,F12,F12,F12,F12,F12,F12
    again hide "a,Ctrl+\\,$f,b,p,drag:200:300:400:420,Ctrl+\\,$f,c" --board
    expect writing_can_be_hidden "$(elements hide) $(notes hide)" "1 ac" ) &
(   # A page is renamed by clicking its name; the keys go back to the notes after.
    again title "a,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,click:615:30,x,y,Return,F12,b" --board
    expect page_renamed "$(grep -h '"name"\|"notes"' "$work"/title/boards/*.json | tr -d '\n')" '  "name": "xy",  "notes": "# xy\nab",' ) &
wait
(   # Going elsewhere while renaming renames the page it was begun on.
    again moved "a,F2,x,y,Ctrl+N,F12,b" --board
    expect rename_stays_with_its_page "$(grep -l '"name": "xy"' "$work"/moved/boards/*.json | xargs grep -h '"notes"')" '  "notes": "# xy\na",' ) &
(   # Escape keeps the old name.
    again kept "a,F2,x,y,Escape,b" --board
    expect rename_can_be_cancelled "$(grep -c '"name": "[A-Z][a-z]*day [a-z]*",' "$work"/kept/boards/*.json) $(notes kept)" "1 ab" ) &
(   # Searching from a page stays there, and the keys go back to the notes after.
    again stay "a,Ctrl+F,F12,F12,z,z,F12,F12,F12,Escape,F12,b" --board
    expect search_stays "$(notes stay) $(ls "$work/stay/journal" 2>/dev/null | wc -l)" "ab 0" ) &
(   # Picking something from the journal goes there.
    mkdir -p "$work/pick/journal/$day"; printf 'hello' > "$work/pick/journal/$day/entry.md"
    again pick "a,Ctrl+F,F12,F12,h,e,l,Return,F12,F12,F12,F12,F12,F12,z" --board
    expect search_opens_day "$(notes pick) $(cat "$work/pick/journal/$day/entry.md")" "a zlo" ) &
(   # Killed while writing notes.
    mkdir -p "$work/killnotes"
    SCRAPBOOK_DATA=$work/killnotes SCRAPBOOK_SHOT=$work/killnotes/x.png \
        SCRAPBOOK_KEYS="h,i,$(printf 'F12,%.0s' $(seq 120))" "$app" --board 2> /dev/null & pid=$!
    sleep 5; kill -9 $pid; wait $pid 2> /dev/null
    expect notes_survive_a_kill "$(notes killnotes)" "hi" ) &
wait
(   # The bar and the header do not draw on the board under them.
    again bar "click:870:745,drag:400:30:900:30" --board
    expect bar_does_not_draw "$(boards bar)" "0" ) &
wait
# The journal lies on textured paper; page notes stay flat. Looking at either writes nothing.
if command -v python3 > /dev/null; then
    shades() { # picture, x: is an empty patch near the bottom one flat colour?
        python3 - "$1" "$2" << 'PY'
import struct, sys, zlib
data, at, idat = open(sys.argv[1], "rb").read(), 8, b""
while at < len(data):
    size, name = struct.unpack(">I4s", data[at:at + 8])
    body = data[at + 8:at + 8 + size]
    if name == b"IHDR": w, h, depth, kind = struct.unpack(">IIBB", body[:10])
    if name == b"IDAT": idat += body
    at += size + 12
assert depth == 8 and kind in (2, 6)
n = 4 if kind == 6 else 3
raw, row, seen, x0 = zlib.decompress(idat), bytearray(w * n), set(), int(sys.argv[2])
for y in range(h):
    line = raw[y * (w * n + 1):(y + 1) * (w * n + 1)]
    new = bytearray(line[1:])
    for i in range(w * n):
        a, b = new[i - n] if i >= n else 0, row[i]
        c = row[i - n] if i >= n else 0
        p = a + b - c
        near = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
        new[i] = (new[i] + (0, a, b, (a + b) // 2, near)[line[0]]) & 255
    row = new
    if h - 90 <= y < h - 60: seen |= {bytes(row[x * n:x * n + 3]) for x in range(x0, x0 + 60)}
print("textured" if len(seen) > 8 else "flat" if len(seen) <= 2 else len(seen))
PY
    }
    for mode in Light Dark; do
        (   mkdir -p "$work/paper$mode"
            printf '[General]\ncolorMode=%s\npaperStyle=Plain\n' $mode > "$work/paper$mode/settings.ini"
            again paper$mode "F12,F12,F12,F12" --journal
            journal=$(shades "$work/paper$mode/shot.png" 300)
            again paper$mode "Ctrl+2,F12,F12,Ctrl+1,F12,F12,F12,F12"
            expect paper_$mode "$journal $(shades "$work/paper$mode/shot.png" 300) $(find "$work/paper$mode" -name '*.md' -o -name '*.json' | wc -l)" "textured flat 0" ) &
    done
    wait
fi
# Three boards for the list; trashed ones must not end up in the real trash.
three() {
    mkdir -p "$work/$1/boards" "$work/trash"
    for n in 1 2 3; do
        printf '{"version":1,"name":"b%s","elements":[{"id":"a","type":"rect","x":0,"y":0,"w":90,"h":60,"color":"ink","filled":false,"thickness":1,"seed":1}]}' \
            $n > "$work/$1/boards/board$n.json"
    done
}
export XDG_DATA_HOME=$work/trash
(   # A double click on the bin takes one board, not the next one too.
    three bin
    again bin "F12,F12,Ctrl+P,F12,F12,F12,F12,click:760:156,click:760:156,F12"
    expect double_click_trashes_one "$(boards bin)" "2" ) &
(   # Escape leaves the name as it was, then closes the list, then keys draw again.
    three name
    again name "F12,F12,Ctrl+P,F12,F12,F12,F12,click:726:156,F12,x,Escape,F12,Escape,F12,drag:600:300:800:420"
    expect rename_cancelled "$(cat "$work"/name/boards/*.json | grep -c '"x"$\|"name": *"x"') $(elements name)" "0 4" ) &
wait
[ ! -e "$work/failed" ]
