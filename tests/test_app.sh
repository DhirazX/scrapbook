#!/bin/sh
# Runs the real app offscreen, presses keys, and checks the entry it leaves on disk.
app=$1
export QT_QPA_PLATFORM=offscreen # also when run by hand: never on the real screen, where it would fail too
export QT_FORCE_STDERR_LOGGING=1 # Fedora otherwise sends warnings to the journal, unseen
export SCRAPBOOK_AS=other # the same keys and scrolling everywhere, also on a Mac
work=$(mktemp -d) || exit 1
trap 'rm -rf "$work"' EXIT
day=$(date +%F)

# macOS has other tools than Linux: what they do not share is only here.
trash=yes
if [ "$(uname)" = Darwin ]; then
    export QT_QUICK_BACKEND=software # what Linux takes by itself without a screen
    [ -n "$CI" ] || trash= # nothing leads the trash elsewhere there, and the user's own is not for tests
fi
command -v timeout > /dev/null || timeout() { shift; "$@"; }
ago() { date -d "$1 days ago" +%F 2> /dev/null || date -v-"$1"d +%F; }
changed_at() { stat -c %.Y "$1" 2> /dev/null || stat -f %Fm "$1"; }
stamps() { find "$1" -type f | sort | while read -r file; do echo "$(changed_at "$file") $(cksum "$file")"; done; }
edit() { sed "$1" "$2" > "$2.edit" && mv "$2.edit" "$2"; }
count() { wc -l | tr -d ' '; }

# Most tests aim at places in a window without the sidebar; those about it say sidebar=open.
settle() { # folder
    mkdir -p "$1"
    [ -n "$sidebar" ] || [ -e "$1/settings.ini" ] || printf '[General]\nsidebarOpen=false\n' > "$1/settings.ini"
    # The places are those of the handwriting font.
    [ -e "$1/settings.ini" ] || echo '[General]' > "$1/settings.ini"
    grep -q '^writingFont=' "$1/settings.ini" || echo 'writingFont=Handwriting' >> "$1/settings.ini"
}

check() { # name, starting text, keys, expected text
    data=$work/$1
    settle "$data"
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
    settle "$data"
    SCRAPBOOK_DATA=$data SCRAPBOOK_SHOT=$data/shot.png SCRAPBOOK_KEYS=$keys "$app" "$@" 2> "$data/log" \
        || { echo "FAIL $data: exited with an error"; cat "$data/log"; touch "$work/failed"; }
    if grep -E 'qml|QML|TypeError|ReferenceError|runtime error' "$data/log"; then
        echo "FAIL $data: warnings above"; touch "$work/failed"
    fi
}
notes() { cat "$work/$1"/boards/*.json 2>/dev/null | sed -n 's/^  "notes": "\(.*\)",$/\1/p' | sed 's/^# [^\\]*\\n//'; }
boards() { find "$work/$1/boards" -name '*.json' 2>/dev/null | count; }
elements() { cat "$work/$1"/boards/*.json 2>/dev/null | grep -oE '"seed"|"type": *"[a-z]*"' | grep -c type; }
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
    again popup "click:689:760,click:700:300,h,i,Ctrl+Comma,F12,F12,Backspace,F12" --board
    expect popup_keeps_text "$(grep -c '"text":"hi"' "$work"/popup/boards/*.json)" "1" ) &
(   # Killed in the middle of typing on a board.
    settle "$work/kill"
    SCRAPBOOK_DATA=$work/kill SCRAPBOOK_SHOT=$work/kill/x.png \
        SCRAPBOOK_KEYS="click:689:760,click:700:300,h,i,$(printf 'F12,%.0s' $(seq 120))" "$app" --board 2> /dev/null & pid=$!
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
    expect page_renamed "$(grep -hE '"name"|"notes"' "$work"/title/boards/*.json | tr -d '\n')" '  "name": "xy",  "notes": "# xy\nab",' ) &
wait
(   # Going elsewhere while renaming renames the page it was begun on.
    again moved "a,F2,x,y,Ctrl+N,F12,b" --board
    expect rename_stays_with_its_page "$(grep -l '"name": "xy"' "$work"/moved/boards/*.json | xargs grep -h '"notes"')" '  "notes": "# xy\na",' ) &
(   # Escape keeps the old name.
    again kept "a,F2,x,y,Escape,b" --board
    expect rename_can_be_cancelled "$(grep -c '"name": "[A-Z][a-z]*day [a-z]*",' "$work"/kept/boards/*.json) $(notes kept)" "1 ab" ) &
(   # Searching from a page stays there, and the keys go back to the notes after.
    again stay "a,Ctrl+F,F12,F12,z,z,F12,F12,F12,Escape,F12,b" --board
    expect search_stays "$(notes stay) $(ls "$work/stay/journal" 2>/dev/null | count)" "ab 0" ) &
(   # Picking something from the journal goes there.
    mkdir -p "$work/pick/journal/$day"; printf 'hello' > "$work/pick/journal/$day/entry.md"
    again pick "a,Ctrl+F,F12,F12,h,e,l,Return,F12,F12,F12,F12,F12,F12,z" --board
    expect search_opens_day "$(notes pick) $(cat "$work/pick/journal/$day/entry.md")" "a zlo" ) &
(   # Killed while writing notes.
    settle "$work/killnotes"
    SCRAPBOOK_DATA=$work/killnotes SCRAPBOOK_SHOT=$work/killnotes/x.png \
        SCRAPBOOK_KEYS="h,i,$(printf 'F12,%.0s' $(seq 120))" "$app" --board 2> /dev/null & pid=$!
    sleep 5; kill -9 $pid; wait $pid 2> /dev/null
    expect notes_survive_a_kill "$(notes killnotes)" "hi" ) &
wait
(   # Choosing another font writes the settings and nothing else.
    mkdir -p "$work/font/journal/$day" "$work/font/boards"
    printf '# hello\nthere' > "$work/font/journal/$day/entry.md"
    printf '{"version":2,"name":"b","notes":"# b\\nnotes","elements":[]}' > "$work/font/boards/b.json"
    find "$work/font" -type f -exec touch -d 2020-01-01T00:00:00 {} +
    before=$(stamps "$work/font")
    open=$(printf 'F12,%.0s' $(seq 8))
    for start in --journal ""; do
        again font "Ctrl+Comma,${open}click:663:322,F12,F12,click:813:322,${open}Escape,$open" $start
        expect font_chosen "$(grep writingFont "$work/font/settings.ini")" "writingFont=NerdFont"
        expect font_is_not_an_edit "$(find "$work/font/journal" "$work/font/boards" "$work/font/.backups" -type f 2>/dev/null | count) $(
            find "$work/font" -type f ! -newermt 2020-01-02 | count)" "2 2"
        edit 's/^writingFont=.*/writingFont=Wingdings/' "$work/font/settings.ini" # unknown: handwriting
    done
    rm "$work/font/settings.ini" "$work"/font/log "$work"/font/shot.png
    expect font_changes_no_file "$(stamps "$work/font")" "$before" ) &
(   # The day above the entry: its arrow leads to the day before, itself to the calendar, a click beside it to the text.
    y=$(ago 1)
    again dayhead "a,click:926:226,F12,F12,F12,F12,b,click:800:130,c,click:440:160,F12,F12,F12,F12,x" --journal
    expect day_leads_around "$(cat "$work/dayhead/journal/$day/entry.md") $(cat "$work/dayhead/journal/$y/entry.md")" "a bc" ) &
(   # The caret stays, and undo takes back words, not the font.
    mkdir -p "$work/fontundo/journal/$day"; printf 'hello' > "$work/fontundo/journal/$day/entry.md"
    open=$(printf 'F12,%.0s' $(seq 8))
    again fontundo "Left,Left,x,Ctrl+Comma,${open}click:663:322,F12,F12,Escape,${open}y,Ctrl+Z,Ctrl+Z,z" --journal
    expect font_keeps_caret_and_undo "$(grep writingFont "$work/fontundo/settings.ini") $(cat "$work/fontundo/journal/$day/entry.md")" "writingFont=Serif helzlo" ) &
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
    if h - 300 <= y < h - 60: seen |= {bytes(row[x * n:x * n + 3]) for x in range(x0, x0 + 100)}
print("textured" if len(seen) > 8 else "flat" if len(seen) <= 2 else len(seen))
PY
    }
    for mode in Light Dark; do
        (   mkdir -p "$work/paper$mode"
            printf '[General]\ncolorMode=%s\npaperStyle=Plain\n' $mode > "$work/paper$mode/settings.ini"
            again paper$mode "F12,F12,F12,F12" --journal
            journal=$(shades "$work/paper$mode/shot.png" 300)
            again paper$mode "Ctrl+2,F12,F12,Ctrl+1,F12,F12,F12,F12"
            expect paper_$mode "$journal $(shades "$work/paper$mode/shot.png" 300) $(find "$work/paper$mode" -name '*.md' -o -name '*.json' | count)" "textured flat 0" ) &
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
names() { for page in "$work/$1"/boards/*.json; do sed -n 's/.*"name": *"\([^"]*\)".*/\1/p' "$page"; echo; done | grep . | sort | tr '\n' ' '; }
setting() { sed -n "s/^$2=//p" "$work/$1/settings.ini"; }
state() { for page in "$work/$1"/boards/*.json; do echo "${page##*/} $(changed_at "$page")"; done; cat "$work/$1"/boards/*.json | cksum; }
f=F12,F12,F12,F12,F12,F12
long=$(printf 'F12,%.0s' $(seq 80))
# With three pages in the sidebar (b3, b2, b1), their rows are at 186, 220 and 254.
pull=hold:100:220,pull:104:223,pull:115:235,pull:130:260,F12,F12,F12,pull:400:400,F12,drop:400:400
sidebar=open
(   # Throwing away twice in a row by mistake takes one page, not the next one too.
    [ -n "$trash" ] || exit 0
    three bin
    again bin "$f,Ctrl+P,$f,Delete,$f,Return,F12,Delete,F12,Return,$f"
    expect double_trash_takes_one "$(boards bin)" "2" ) &
(   # Escape leaves the name as it was, then the sidebar, then keys draw again.
    three name
    again name "$f,Ctrl+P,Down,F2,F12,x,Escape,F12,Escape,F12,drag:900:300:1000:420"
    expect rename_cancelled "$(names name)$(elements name)" "b1 b2 b3 4" ) &
(   # Open the first time, without being asked for; a click opens a page, ready to write on.
    three row
    again row "$f,click:100:220,F12,F12,z"
    expect sidebar_opens_pages "$(grep -l 'z"' "$work"/row/boards/*.json | sed 's/.*boards.//') $(setting row lastBoard)" "board2.json board2" ) &
(   # Closed, it stays closed next time, and what is typed meanwhile is kept.
    three closed
    again closed "$f,Ctrl+B,x,$f"
    again closed "$f,click:100:220,y"
    expect sidebar_stays_closed "$(setting closed sidebarOpen) $(setting closed lastBoard) $(notes closed | tr -d 'xy')" "false board3 "
    again closed "$f,click:28:28,$f,click:100:220,$f"
    expect sidebar_stays_open "$(setting closed sidebarOpen) $(setting closed lastBoard)" "true board2" ) &
wait
(   # A new page is listed at once, above the others, but leaves no file if nothing is put on it.
    three begun; before=$(state begun)
    again begun "$f,Ctrl+N,$f,click:100:220,$f"
    expect new_page_is_listed "$(setting begun lastBoard) $(boards begun) $(state begun)" "board3 3 $before" ) &
(   # The settings are a page: no key gets past them, and the same keys or Escape lead back.
    three options
    again options "$f,a,Ctrl+Comma,$f,x,Alt+Left,Ctrl+Comma,F12,b,Ctrl+Comma,$f,y,Escape,F12,c,Ctrl+Comma,F12,click:100:220,$f,d"
    expect settings_page "$(sed -n 's/^  "notes": ".*\\n\(.*\)",$/\1/p' "$work/options/boards/board3.json") $(sed -n 's/^  "notes": ".*\\n\(.*\)",$/\1/p' "$work/options/boards/board2.json")" "abc d" ) &
(   # What was just written is saved with its own page.
    three switch
    again switch "$f,a,click:100:220,b,click:100:254,c,Ctrl+P,Return,d"
    expect switching_saves "$(for n in 3 2 1; do sed -n 's/^  "notes": ".*\\n\(.*\)",$/\1/p' "$work/switch/boards/board$n.json"; done | tr '\n' ' ')" "a b cd " ) &
(   # Looking at days makes no files; writing on one does.
    three days; before=$(state days)
    again days "$f,click:100:658,$f,click:100:692,$f,click:100:624,$f,Ctrl+1,$f"
    expect days_leave_nothing "$(find "$work/days/journal" -name '*.md' 2>/dev/null | count) $(state days)" "0 $before"
    again days "$f,click:100:658,$f,s"
    expect sidebar_opens_days "$(cat "$work/days/journal/$(ago 1)/entry.md") $(ls "$work/days/journal")" "s $(ago 1)" ) &
(   # A pin moves the page to the top and touches no file; throwing the page away forgets it.
    three pin; before=$(state pin)
    again pin "$f,Ctrl+P,Down,Down,Menu,F12,Down,F12,Return,$f,Escape"
    expect pin_is_kept_apart "$(setting pin pinnedPages) $(state pin)" "board1 $before"
    again pin "$f,click:100:186,$f"
    expect pinned_is_first "$(setting pin lastBoard)" "board1"
    [ -n "$trash" ] || exit 0
    again pin "$f,Ctrl+P,Delete,F12,F12,Return,$f"
    expect trash_forgets_the_pin "$(names pin)$(setting pin pinnedPages)" "b2 b3 " ) &
(   # From the menu of a row.
    three copy
    again copy "$f,rclick:100:220,$f,click:150:311,$f,q"
    expect duplicate "$(names copy)$(notes copy)" "b1 b2 b2 copy b3 q" ) &
wait
(   # Renaming in the row, by keys; what follows does not reach the page.
    three inrow
    again inrow "$f,Ctrl+P,Down,F2,F12,x,y,Return,F12,z,$f"
    expect rename_in_the_row "$(names inrow)$(grep -c 'z"' "$work"/inrow/boards/*.json | grep -vc ':0')" "b1 b3 xy 0" ) &
(   # After the mouse did something in the sidebar, the keys are still with the page.
    three mouse
    again mouse "$f,rclick:100:220,$f,click:150:277,$f,z,rclick:100:254,$f,Escape,F12,y,$f"
    expect keys_stay_with_the_page "$(setting mouse pinnedPages) $(sed -n 's/^  "notes": "\(.*\)",$/\1/p' "$work/mouse/boards/board3.json")" 'board2 # b3\nzy' ) &
(   # The name follows the title.
    three live
    again live "$f,Ctrl+Home,End,q,$f,$f,$f"
    expect title_renames "$(names live)" "b1 b2 b3q " ) &
if [ "$(id -u)" != 0 ]; then
(   # A folder that cannot be written to: nothing changes, and nothing breaks.
    three stuck; printf '[General]\npinnedPages=board2\n' > "$work/stuck/settings.ini"
    before=$(state stuck); chmod 500 "$work/stuck/boards"
    again stuck "$f,Ctrl+P,Up,F12,Delete,F12,Return,$f,F2,F12,x,Return,$f,Menu,F12,Down,Down,F12,Return,$f"
    chmod 700 "$work/stuck/boards"
    expect refused_changes_change_nothing "$(state stuck) $(setting stuck pinnedPages)" "$before board2" ) &
fi
(   # Changed by another program: the page stays, with what was written, until that is settled.
    three clash; other=$(cksum < "$work/clash/boards/board2.json")
    { sleep 3; edit 's/"name": *"b3"/"name":"theirs"/' "$work/clash/boards/board3.json"; } &
    again clash "a,$long,b,click:100:220,F12,z,$f"
    wait
    expect conflict_stays_put "$(names clash)$(setting clash lastBoard) $(cksum < "$work/clash/boards/board2.json")" "b1 b2 theirs board3 $other" ) &
wait
(   # A click with a slightly unsteady hand is still a click.
    three shaky
    again shaky "$f,hold:100:220,pull:103:222,drop:104:223,F12,F12,u"
    expect a_shaky_click_opens "$(setting shaky lastBoard) $(notes shaky)" "board2 u" ) &
(   # A narrow window starts uncovered, whatever the setting; covered, the page gets no keys or clicks.
    three narrow; printf '[General]\nsidebarOpen=true\n' > "$work/narrow/settings.ini"
    again narrow "size:800:800,$f,x,Ctrl+B,$f,y,Ctrl+\\,Alt+Left,drag:500:600:700:700,$f,z,$f,Ctrl+B,$f,w,Escape,q"
    expect narrow_is_not_covered "$(notes narrow) $(elements narrow) $(setting narrow drawingOnly)$(setting narrow lastBoard)" "xzq 3 board3"
    expect narrow_keeps_the_setting "$(setting narrow sidebarOpen)" "true"
    again narrow "size:800:800,$f,Ctrl+B,$f,click:100:220,$f,k,drag:500:600:700:700"
    expect narrow_closes_after_a_pick "$(setting narrow lastBoard) $(elements narrow) $(grep -c '\\nk"' "$work/narrow/boards/board2.json")" "board2 4 1" ) &
(   # Picking a page up is not a click on it.
    three lift
    again lift "$f,$pull,$f,Ctrl+P,Escape,F12,w"
    expect dragging_is_not_clicking "$(setting lift lastBoard) $(notes lift)" "board3 w" ) &
(   # Nor in a narrow window, where the sidebar makes way for it.
    three liftover
    again liftover "size:800:800,$f,Ctrl+B,$f,$pull,$f,v"
    expect dragging_uncovers_the_page "$(setting liftover lastBoard) $(notes liftover)" "board3 v" ) &
(   # The journal first: keys stay there although the pages are being listed behind it.
    three diary; printf '[General]\nstartOn=StartJournal\n' > "$work/diary/settings.ini"; before=$(state diary)
    again diary "h,i,$f,j"
    expect journal_with_sidebar "$(cat "$work/diary/journal/$day/entry.md") $(state diary)" "hij $before"
    again diary "$f,click:100:220,$f,k"
    expect from_journal_to_page "$(grep -l '\\nk"' "$work"/diary/boards/*.json | sed 's/.*boards.//')" "board2.json" ) &
wait
(   # A second launch gets past an open menu. By itself, as it depends on when that comes.
    three past
    again past "$f,Ctrl+P,Menu,${long}x" &
    sleep 3
    SCRAPBOOK_DATA=$work/past "$app" --new 2> /dev/null
    wait
    expect second_launch_closes_menu "$(boards past) $(notes past)" "4 x" ) &
wait
# The same three, last changed yesterday: b3, b2, b1 again.
yesterdays() {
    three "$1"
    for n in 1 2 3; do touch -d "$(ago 1)T12:0$n:00" "$work/$1/boards/board$n.json"; done
}
(   # Saving moves a page to another group; the keyboard goes with it, and Delete is for that page.
    [ -n "$trash" ] || exit 0
    yesterdays follow; printf '[General]\nlastBoard=board2\n' > "$work/follow/settings.ini"
    again follow "$f,a,Ctrl+P,$f,$f,$f,Delete,$f,Return,$f"
    expect keyboard_follows_a_saved_page "$(names follow)" "b1 b3 " ) &
(   # So does renaming.
    [ -n "$trash" ] || exit 0
    yesterdays follow2
    again follow2 "$f,Ctrl+P,Down,F2,F12,x,y,Return,$f,Delete,$f,Return,$f"
    expect keyboard_follows_a_renamed_page "$(names follow2)" "b1 b3 " ) &
(   # The only page there is, renamed with the mouse: its row is made anew, and the keys still go back.
    yesterdays only; rm "$work"/only/boards/board[12].json
    again only "$f,rclick:100:186,$f,click:150:203,$f,x,y,Return,$f,z,$f"
    expect keys_return_after_renaming_the_only_page "$(names only)$(notes only)" "xy z" ) &
(   # The window gets too narrow for the sidebar, which had the keyboard.
    three shrink
    again shrink "$f,Ctrl+P,F12,size:800:800,F12,F12,z,$f"
    expect keys_survive_a_smaller_window "$(notes shrink)" "z" ) &
(   # Asking for the section that is open already takes the keyboard there too.
    three there
    again there "$f,Ctrl+P,Ctrl+1,p,Ctrl+2,F12,Ctrl+P,Ctrl+2,q,Ctrl+P,Ctrl+T,r,$f"
    expect sections_take_the_keyboard "$(notes there) $(cat "$work/there/journal/$day/entry.md")" "p qr"
    again there "$f,Ctrl+2,F12,Ctrl+P,Alt+Left,s,$f"
    expect days_take_the_keyboard "$(cat "$work/there/journal/$(ago 1)/entry.md")" "s" ) &
wait
(   # Keys that change a page bring it into view first, if the wheel took it out.
    mkdir -p "$work/far/boards"
    for n in $(seq 10 60); do
        printf '{"version":1,"name":"b%s","elements":[]}' "$n" > "$work/far/boards/board$n.json"
        touch -d "${day}T00:00:$(printf %02d $((n - 10)))" "$work/far/boards/board$n.json"
    done
    again far "$f,Ctrl+P,F12,wheel:100:300:-1200,$f,Menu,$f,Escape,$f,click:100:220,$f"
    expect keys_show_what_they_are_for "$(setting far lastBoard)" "board59" ) &
(   # A low window hides the older days; Return must not open one that cannot be seen.
    three low
    again low "$f,Ctrl+P,Down,Down,Down,Down,F12,size:1240:450,F12,F12,Return,F12,s,$f"
    expect hidden_days_get_no_keys "$(ls "$work/low/journal")" "$day" ) &
if command -v python3 > /dev/null; then
(   # Written on again, a page is under "today" at once: the list looks as it does after a new start.
    # A pin that comes and goes leaves a heading behind, which Qt uses again.
    yesterdays heading; touch -d "$(ago 40)T12:00:00" "$work/heading/boards/board2.json"; touch -d "$(ago 80)T12:00:00" "$work/heading/boards/board1.json"
    side() { # the sidebar's part of a picture, apart from the header
        python3 - "$1" << 'PY'
import hashlib, struct, sys, zlib
data, at, idat = open(sys.argv[1], "rb").read(), 8, b""
while at < len(data):
    size, name = struct.unpack(">I4s", data[at:at + 8])
    body = data[at + 8:at + 8 + size]
    if name == b"IHDR": w, h, depth, kind = struct.unpack(">IIBB", body[:10])
    if name == b"IDAT": idat += body
    at += size + 12
n = 4 if kind == 6 else 3
raw, row, seen = zlib.decompress(idat), bytearray(w * n), hashlib.md5()
for y in range(h):
    line = raw[y * (w * n + 1):(y + 1) * (w * n + 1)]
    new = bytearray(line[1:])
    for i in range(240 * n): # what is left of it does not depend on the rest
        a, b = new[i - n] if i >= n else 0, row[i]
        c = row[i - n] if i >= n else 0
        p = a + b - c
        near = min((abs(p - a), 0, a), (abs(p - b), 1, b), (abs(p - c), 2, c))[2]
        new[i] = (new[i] + (0, a, b, (a + b) // 2, near)[line[0]]) & 255
    row = new
    if y >= 58: seen.update(bytes(row[:239 * n]))
print(seen.hexdigest())
PY
    }
    again heading "$f,Ctrl+P,Down,Menu,F12,Down,F12,Return,$f,Menu,F12,Down,F12,Return,$f,Escape,F12,a,$f,$f,$f,$f"
    after=$(side "$work/heading/shot.png")
    again heading "$f,$f,$f"
    expect headings_keep_up "$after" "$(side "$work/heading/shot.png")" ) &
fi
wait
sidebar=
# Links between pages. garden is there already; "here" is the page being written.
garden() {
    mkdir -p "$work/$1/boards"
    printf '{\n  "version": 2,\n  "name": "garden",\n  "notes": "# garden\\nbeans%s",\n  "elements": []\n}\n' "$2" \
        > "$work/$1/boards/20261201-080000-aaaa.json"
}
gardens() { sed -n 's/^  "notes": "# garden\\n\(.*\)",$/\1/p' "$work/$1/boards/20261201-080000-aaaa.json"; }
here() { find "$work/$1/boards" -name '*.json' ! -name '20261201*' -exec cat {} + | sed -n 's/^  "notes": "# [^\\]*day [^\\]*\\n\(.*\)",$/\1/p'; }
wait12=F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12
(   # Picked with Return while typing, which goes on behind it.
    garden link
    again link "a,[,[,g,a,Return,b" --board
    expect link_is_picked "$(here link) $(grep -h '"links"' "$work"/link/boards/*.json)" 'a[[garden]]b   "links": {"garden":"20261201-080000-aaaa"},' ) &
(   # The arrows choose; the last choice makes a page, without leaving this one.
    garden make
    again make "[,[,g,Down,Tab,b" --board
    expect link_makes_a_page "$(boards make) $(here make) $(grep -c '"notes": "# g\\n"' "$work"/make/boards/*.json | grep -c ':1')" '3 [[g]]b 1' ) &
(   # Escape leaves the text alone, and Return is Return again.
    garden leave
    again leave "[,[,g,Escape,Return,b" --board
    expect link_list_closes "$(here leave) $(boards leave)" '[[g\nb 2' ) &
(   # The list goes away with the keyboard, and never catches keys meant for something else.
    garden away
    again away "[,[,g,Ctrl+F,F12,F12,Escape,F12,Return,b" --board
    expect link_list_goes_away "$(here away) $(boards away)" '[[g\nb 2' ) &
wait
(   # A click on a link opens it, once the page is saved.
    garden click
    again click "[,[,g,a,Return,F12,click:90:131,$wait12,z" --board
    expect link_opens "$(here click) $(gardens click)" '[[garden]] beansz' ) &
(   # With the caret in it already, a click only moves the caret.
    garden inside
    again inside "[,[,g,a,Return,Left,Left,Left,click:90:131,$wait12,x" --board
    expect link_can_be_edited "$(here inside | tr -d x) $(here inside | grep -c 'g[a-z]*x[a-z]*n') $(gardens inside)" '[[garden]] 1 beans' ) &
(   # So does Ctrl+Return in it, and one that leads nowhere makes the page.
    garden follow
    again follow "[,[,g,a,Return,Ctrl+Return,$wait12,z" --board
    expect link_opens_by_key "$(here follow) $(gardens follow)" '[[garden]] beansz' ) &
(   garden nowhere
    again nowhere "[,[,n,e,w,Escape,],],Ctrl+Return,$wait12,z" --board
    expect missing_page_is_made "$(boards nowhere) $(here nowhere) $(grep -ch '"notes": "# new\\nz"' "$work"/nowhere/boards/*.json | sort -r | head -1)" '3 [[new]] 1' ) &
wait
(   # The page linked to says so, and leads back.
    garden back
    again back "[,[,g,a,Return,Ctrl+Return,$wait12,click:180:738,$wait12,z" --board
    expect linked_from "$(here back) $(gardens back)" '[[garden]]z beans' ) &
(   # A page dropped on the notes becomes a link.
    garden drop
    again drop "a,F12,page:300:300:20261201-080000-aaaa,F12,b" --board
    expect dropped_page "$(here drop)" 'a [[garden]]b' ) &
(   # Just looking changes no file.
    garden look ' [[garden]] [[none]]'
    before=$(cat "$work"/look/boards/*.json)
    again look "F12,[,F12,Ctrl+Z,$wait12,Ctrl+N,F12,Alt+Left,F12"
    expect looking_changes_nothing "$(cat "$work"/look/boards/*.json)" "$before" ) &
(   # The journal has no links.
    again nolinks "[,[,Return,b" --journal
    expect journal_has_no_links "$(cat "$work/nolinks/journal/$day/entry.md" | tr '\n' '/')" '[[/b' ) &
wait
if command -v python3 > /dev/null; then
picture() { # path, width, height
    python3 - "$@" << 'PY'
import struct, sys, zlib
w, h = int(sys.argv[2]), int(sys.argv[3])
chunk = lambda name, body: struct.pack(">I", len(body)) + name + body + struct.pack(">I", zlib.crc32(name + body))
open(sys.argv[1], "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
    + chunk(b"IDAT", zlib.compress((b"\0" + b"\x40\x90\xc0" * w) * h)) + chunk(b"IEND", b""))
PY
}
kept() { find "$work/$1/boards/pictures" -name '*.png' 2>/dev/null | count; }
shown() { cat "$work/$1"/boards/*.json 2>/dev/null | grep -o '"picture": *"[0-9a-f]*.png"' | count; }
picture "$work/a.png" 300 200
picture "$work/b.png" 6000 4000
printf 'words' > "$work/c.png"
(   # Dropped on the drawing and on the notes, pasted while writing; the keys stay with the notes.
    again pictures "a,file:800:400:$work/a.png,F12,file:200:300:$work/a.png,F12,clip:$work/a.png,Ctrl+V,F12,b" --board
    expect pictures_added "$(shown pictures) $(kept pictures) $(notes pictures)" "3 1 ab" ) &
(   # Closing or leaving at once loses none, and it stays on its own page.
    again hasty "file:800:400:$work/b.png,close" --board
    expect closing_keeps_the_picture "$(shown hasty) $(kept hasty)" "1 1"
    again hasty "a,file:800:400:$work/b.png,Ctrl+N,b" --board
    expect picture_stays_with_its_page "$(grep -l '\\na"' "$work"/hasty/boards/*.json | xargs grep -c '"picture"') $(boards hasty)" "1 3" ) &
(   # What is not a picture says so and leaves nothing behind.
    again nopicture "file:800:400:$work/c.png,F12,F12" --board
    expect not_a_picture "$(boards nopicture) $(kept nopicture)" "0 0" ) &
wait
fi
# The mouse in the notes of a page, where links lie over the text: a click places the caret,
# also inside a selection, which it takes away; a link still opens.
clicks() { # name, keys, expected notes
    mkdir -p "$work/$1/boards"
    printf '{\n  "version": 2,\n  "name": "Trip",\n  "notes": "# Trip\\none two three four\\nsecond [[Trip]]",\n  "elements": []\n}\n' > "$work/$1/boards/p.json"
    printf '[General]\nsidebarOpen=false\nlastBoard=p\n' > "$work/$1/settings.ini"
    again "$1" "$f,$2,F12,x,$f"
    expect "$1" "$(sed -n 's/^  "notes": "\(.*\)",$/\1/p' "$work/$1/boards/p.json")" "$3"
}
one='# Trip\none two three four\nsecond [[Trip]]'
clicked='# Trip\none twox three four\nsecond [[Trip]]'
clicks click_places_caret "click:120:131" "$clicked" &
clicks click_in_selection "Ctrl+A,F12,click:120:131" "$clicked" &
clicks click_beside_selection "drag:36:131:90:131,F12,click:120:131" "$clicked" &
clicks shaky_click_in_selection "Ctrl+A,F12,hold:120:131,pull:122:132,drop:122:132" "$clicked" &
wait
clicks dragging_words_keeps_them "drag:36:131:150:131,$f,hold:90:131,pull:110:131,pull:130:135,$f,pull:800:300,drop:800:300,$f,click:200:500" "${one}x" &
clicks click_below_selection "Ctrl+A,F12,click:200:500" "${one}x" &
clicks drag_selects "drag:36:131:120:131" '# Trip\nx three four\nsecond [[Trip]]' &
clicks second_click_in_place "Ctrl+A,F12,hold:120:131,drop:120:131,F12,F12,F12,F12,F12,F12,F12,F12,F12,F12,click:120:131" "$clicked" &
wait
(   # A click on the name in a link opens its page, which is made if there is none.
    mkdir -p "$work/clicklink/boards"
    printf '{\n  "version": 2,\n  "name": "Trip",\n  "notes": "# Trip\\n[[Tent]] here",\n  "elements": []\n}\n' > "$work/clicklink/boards/p.json"
    printf '[General]\nsidebarOpen=false\nlastBoard=p\n' > "$work/clicklink/settings.ini"
    again clicklink "$f,click:80:131,$f,$f,y,$f"
    expect a_click_makes_the_page "$(boards clicklink)" "2" ) &
wait
# Only the writing, or only the drawing, page by page.
(   three sides; before=$(cksum < "$work/sides/boards/board3.json")
    printf '[General]\nlastBoard=board3\nsidebarOpen=false\n' > "$work/sides/settings.ini"
    again sides "$f,Ctrl+\\,F12,Ctrl+\\,$f,drag:800:300:1000:420,$f,Alt+Left,$f,drag:800:300:1000:420,$f"
    expect hidden_board_takes_no_strokes "$([ "$before" = "$(cksum < "$work/sides/boards/board3.json")" ] && echo same) $(setting sides writingOnly)" "same board3"
    expect others_keep_their_board "$(elements sides)" "4"
    edit "s/^lastBoard=.*/lastBoard=board3/" "$work/sides/settings.ini" # these names tell no date, so the order changed
    again sides "$f,Ctrl+\\,F12,Ctrl+\\,$f,a,p,drag:800:300:1000:420,$f"
    expect one_key_goes_through_all "$(setting sides writingOnly)-$(setting sides drawingOnly) $(elements sides)" "-board3 5" ) &
(   three alone; printf '[General]\nlastBoard=board3\nsidebarOpen=false\nwritingOnly=board3\n' > "$work/alone/settings.ini"
    again alone "$f,x,$f,click:1160:67,$f,click:1047:88,$f,y,drag:800:300:1000:420,$f"
    expect the_switch_brings_it_back "$(setting alone writingOnly) $(elements alone) $(notes alone)" " 4 xy" ) &
(   three threeway; printf '[General]\nlastBoard=board3\nsidebarOpen=false\n' > "$work/threeway/settings.ini"
    again threeway "$f,click:1150:88,$f,$f,p,drag:200:300:400:420,$f,click:1160:67,$f,click:966:88,$f,z,$f"
    expect the_switch_picks_either "$(setting threeway writingOnly)-$(setting threeway drawingOnly) $(elements threeway) $(notes threeway)" "board3- 4 z" ) &
(   # Once something is done on the page the switch is out of the way, and takes no clicks.
    three tuckclick; printf '[General]\nlastBoard=board3\nsidebarOpen=false\nwritingOnly=board3\n' > "$work/tuckclick/settings.ini"
    again tuckclick "$f,click:300:500,$f,click:1047:88,$f"
    expect a_click_puts_the_switch_away "$(setting tuckclick writingOnly)" "board3" ) &
(   three tuckstroke; printf '[General]\nlastBoard=board3\nsidebarOpen=false\n' > "$work/tuckstroke/settings.ini"
    again tuckstroke "$f,drag:800:300:1000:420,$f,click:966:88,$f"
    expect a_stroke_puts_the_switch_away "$(setting tuckstroke writingOnly)" "" ) &
(   three push; printf '[General]\nlastBoard=board3\nsidebarOpen=false\n' > "$work/push/settings.ini"
    again push "$f,drag:496:400:1225:400,$f,x"
    expect pushed_out_of_sight "$(setting push writingOnly) $(notes push)" "board3 x" ) &
wait
# Tasks. In the journal the boxes of the first two lines are at 290:294 and 290:332.
long=$(printf 'long words %.0s' $(seq 30))
# A click ticks, and only that: the caret stays, and one undo takes it back.
run task_click "$(printf -- '- [ ] one\n- [ ] two')" "click:290:294,F12,a" "$(printf -- '- [x] one\n- [ ] twoa')" &
run task_undo   "$(printf -- '- [ ] one\n- [ ] two')" "click:290:294,F12,click:290:332,F12,Ctrl+Z" "$(printf -- '- [x] one\n- [ ] two')" &
# A day that fits is seen from its title on, though the caret is at its end.
run fits_from_the_top "$(printf -- '- [ ] one\n2\n3\n4\n5\n6\n7\n8\n9')" "click:290:294,F12,a" "$(printf -- '- [x] one\n2\n3\n4\n5\n6\n7\n8\n9a')" &
run task_twice  "- [ ] one" "hold:290:294,drop:290:294,hold:290:294,drop:290:294,hold:290:294,drop:290:294,F12,b" "- [x] oneb" &
run task_key    "- [ ] one" "Ctrl+Space,c,Return,d" "$(printf -- '- [x] onec\n- [ ] d')" &
wait
run task_code   "$(printf -- '```\n- [ ] one\n```\nx')" "click:290:332,F12,F12" "$(printf -- '```\n- [ ] one\n```\nx')" &
run task_text   "- [ ] one" "click:311:294,z" "- [ ] zone" &
run task_wraps  "$(printf -- '- [ ] %s\n- [ ] two' "$long")" "click:290:522,F12,a" "$(printf -- '- [ ] %s\n- [x] twoa' "$long")" &
# Ticking far away from the caret does not scroll there, or the second click would miss.
lines=$(seq 60)
run task_stays  "$(printf -- '- [ ] one\n- [ ] two\n%s' "$lines")" "wheel:600:400:9000,F12,F12,F12,F12,F12,F12,F12,F12,click:290:294,F12,click:290:332,F12,a" \
    "$(printf -- '- [x] one\n- [x] two\n%sa' "$lines")" &
(   # On a page too, where links lie over the text.
    again task "Ctrl+Space,o,n,e,F12,click:62:131,F12,t" --board
    expect task_in_notes "$(notes task)" "- [x] onet" ) &
wait
# The user's own config file.
config() { mkdir -p "$work/$1"; printf "$2" > "$work/$1/config.toml"; }
config keymoved '[keys]\njournal = "Ctrl+J"\npages = "Ctrl+2"\n[writing]\nsize = 30\n[colors.light]\npaper = "#dde8f0"\n'
run keymoved "hello" "Ctrl+2,$f,x,Ctrl+J,$f,y" "helloy" &
config keyoff '[keys]\npages = ""\n'
run keyoff "hello" "Ctrl+1,x" "hellox" &
config slip '[look]\nmode = "drak"\n[writing]\nwidth = 500\n'
run slip "hello" "$f,x,Ctrl+Comma,$f,$f,Escape,y" "helloxy" &
wait
# Exporting. The files go to a folder of the test's own.
sends() { # name, more settings
    mkdir -p "$work/$1/out"
    printf '[General]\nsidebarOpen=false\nexportFolder=%s\n%s' "$work/$1/out" "$2" > "$work/$1/settings.ini"
}
sent() { (cd "$work/$1/out" && find . -type f | sort | tr '\n' ' '); }
half=F12,F12,F12,F12,F12,F12,F12,F12,F12,F12
(   # Both halves, twice: the second does not replace the first.
    sends exportboth; again exportboth "h,i,drag:700:300:900:420,$half,click:300:131,Ctrl+E,$f,Return,$half,Return,$f,Ctrl+E,$f,Return,$half,Return,F12,y" --board
    expect export_never_replaces "$(ls "$work/exportboth/out" | count) $(for pdf in "$work"/exportboth/out/*.pdf; do head -c 4 "$pdf"; done)" "2 %PDF%PDF"
    # The keyboard is back in the writing, and exporting is no edit of its own.
    expect export_gives_keys_back "$(notes exportboth)" "hiy" ) &
(   sends exportmd; again exportmd "h,i,$half,Ctrl+E,$f,click:615:372,$f,Return,$half" --board
    expect export_only_writing "$(sent exportmd | sed 's/ [^ ]*\././')$(tail -n 1 "$work"/exportmd/out/*.md)" "$(sent exportmd | sed 's/ [^ ]*\././')hi" ) &
(   # From the sidebar, another page than the open one; that one is opened.
    three exportrow; mkdir -p "$work/exportrow/out"
    printf '[General]\nlastBoard=board3\nsidebarOpen=true\nexportFolder=%s\n' "$work/exportrow/out" > "$work/exportrow/settings.ini"
    before=$(state exportrow)
    again exportrow "$f,rclick:100:220,$f,click:150:348,$f,Return,$half,Return"
    expect export_from_the_sidebar "$(ls "$work/exportrow/out" | count) $(setting exportrow lastBoard) $(state exportrow)" "1 board2 $before" ) &
(   # The writing of an empty page is only its title: there is nothing to export.
    sends exportnone; again exportnone "Ctrl+E,$f,Return,$half,Escape,F12,x" --board
    expect export_nothing "$(sent exportnone)$(notes exportnone)" "x" ) &
(   sends exportday; mkdir -p "$work/exportday/journal/$day"; printf 'dear' > "$work/exportday/journal/$day/entry.md"
    again exportday "$f,Ctrl+E,$f,Return,$half,Return,F12,s" --journal
    expect export_a_day "$(sent exportday)$(cat "$work/exportday/journal/$day/entry.md")" "./$day.pdf dears" ) &
wait
# Text files from elsewhere.
opens() { # name, file, content, keys
    mkdir -p "$work/$1"; printf "$3" > "$work/$1/$2"
    again "$1" "$4" "$work/$1/$2"
}
(   opens filemd list.md '# A\n\n- one' "$f,Ctrl+End,Return,t,w,o"
    expect file_is_edited_in_place "$(cat "$work/filemd/list.md")$(boards filemd)" "$(printf '# A\n\n- one\n- two0')" ) &
(   opens filetxt list.txt '# A\r\n- one\r\n' "$f,Down,End,Return,x,F12,Ctrl+1,$f,p"
    expect txt_stays_txt "$(LC_ALL=C od -An -c "$work/filetxt/list.txt" | tr -d ' \n')$(notes filetxt)" '#A\r\n-one\r\nx\r\np' ) &
(   # The whiteboard needs a page: Escape stays, Return makes one and leaves the file alone.
    opens fileask list.txt 'one' "$f,Ctrl+\\,$f,Escape,$f,x,Ctrl+\\,$f,Return,$f,$f,y,drag:800:300:900:420,$f"
    expect file_becomes_a_page "$(cat "$work/fileask/list.txt") $(sed -nE 's/^  "(name|notes)": "(.*)",$/\2/p' "$work"/fileask/boards/*.json | tr '\n' ' ')$(elements fileask)" 'xone list # list\nxoney 1' ) &
(   opens fileclose a.md 'one' "$f,x,Ctrl+W,$f,y"
    expect file_closes "$(cat "$work/fileclose/a.md") $(notes fileclose)" "xone y" ) &
wait
# Pages longer than the window: seen from the top, or from where they were edited.
tall() { # name: page "b" is open, "a" is the older one
    mkdir -p "$work/$1/boards"
    for n in a b; do
        printf '{"version":2,"name":"%s","notes":"# %s%s","elements":[]}' $n $n "$(for i in $(seq 10 69); do printf '\\nline%s' $i; done)" > "$work/$1/boards/2026010$([ $n = a ] && echo 1 || echo 2)-000000-$n.json"
    done
    printf '[General]\nsidebarOpen=false\nlastBoard=20260102-000000-b\n' > "$work/$1/settings.ini"
}
changed() { cat "$work/$1"/boards/*.json | grep -oE 'line[0-9]*[x-z][0-9x-z]*|[x-z][a-z]*line[0-9]*' | tr '\n' ' '; }
(   tall topclick; again topclick "$f,click:300:131,$f,x,$f"
    expect page_opens_at_the_top "$(changed topclick)" "line10x " ) &
(   tall toptype; again toptype "$f,x,$f,click:300:131,F12,y,$f"
    expect typing_goes_on_at_the_end "$(changed toptype | grep -c line69x)$(changed toptype | grep -c line10y)" "10" ) &
(   tall toparrow; again toparrow "$f,Down,End,x,$f"
    expect arrows_start_in_view "$(changed toparrow)" "line10x " ) &
(   # Leafing away and back: from the top if only read, but where it was if edited.
    tall topback; again topback "$f,Alt+Left,$f,Alt+Right,$f,click:300:169,F12,x,$f,Alt+Left,$f,click:300:131,F12,y,$f,Alt+Right,$f,z,$f"
    expect edited_page_keeps_its_place "$(changed topback)" "line10y line11xz " ) &
wait
(   # A second launch hands the file over to the window that is open, here with an odd name.
    mkdir -p "$work/filetwo"; printf 'one' > "$work/filetwo/a b%20 ñ.md"; settle "$work/filetwo"
    { sleep 2; cd "$work/filetwo" && SCRAPBOOK_DATA=$work/filetwo timeout 10 "$app" "a b%20 ñ.md"; } &
    again filetwo "$(printf 'F12,%.0s' $(seq 80))x"; wait
    expect file_reaches_the_open_window "$(cat "$work/filetwo/a b%20 ñ.md")" "xone" ) &
(   opens filebad b.txt 'caf\351' "$f,x,Ctrl+W,$f,y"
    expect file_not_text_is_left "$(LC_ALL=C od -An -c "$work/filebad/b.txt" | tr -d ' \n') $(notes filebad)" 'caf351 y' ) &
# Links to the web open with a click, but not while they are being edited.
(   opens weblink a.md 'x\n\nhttps://a.b/c and [words](https://d.e)' "$f,click:310:169,$f,click:500:300,$f,click:500:169,$f"
    expect web_links_open "$(tr '\n' ' ' < "$work/weblink/shot.png.opened")$(cat "$work/weblink/a.md" | count)" "https://a.b/c https://d.e 2" ) &
(   # Copied by a right click, from an address and from words; the keyboard is back in the text after.
    opens webcopy a.md 'x\n\nhttps://a.b/c and [words](https://d.e)' "$f,rclick:500:169,$f,click:540:192,$f,Ctrl+End,Return,Ctrl+V,F12,rclick:310:169,$f,click:350:192,$f,Ctrl+V,F12,z,$f"
    expect link_copied "$(tail -n 1 "$work/webcopy/a.md") $(ls "$work/webcopy" | grep -c opened)" "https://d.ehttps://a.b/cz 0" ) &
(   opens webkey a.md 'https://a.b/c' "$f,Right,Right,Ctrl+Return,F12,click:310:93,$f,y"
    expect web_link_by_keys "$(cat "$work/webkey/shot.png.opened") $(grep -c y "$work/webkey/a.md")" "https://a.b/c 1" ) &
(   again wide "a,$f" --board; printf '[General]\nwritingWidth=Full\nsidebarOpen=false\n' > "$work/wide/settings.ini"
    again wide "$f,$f,b"; expect full_width "$(notes wide) $(setting wide writingWidth)" "ab Full" ) &
wait
# Zooming the writing: keys while it has the keyboard, or Ctrl and the wheel over it.
(   again zoomkeys "a,Ctrl+=,Ctrl++,b" --board
    expect zoom_with_keys "$(setting zoomkeys writingZoom) $(notes zoomkeys)" "125 ab" ) &
(   again zoomback "a,Ctrl+-,Ctrl+-,Ctrl+-,Ctrl+0,b" --board
    expect zoom_back "$(setting zoomback writingZoom) $(notes zoomback)" "100 ab" ) &
(   again zoomwheel "a,zoom:200:400:120,zoom:200:400:40,zoom:200:400:40,b" --board
    expect zoom_with_wheel "$(setting zoomwheel writingZoom) $(notes zoomwheel)" "110 ab" ) &
(   # The whiteboard zooms by itself.
    again zoomboard "drag:700:300:900:420,F12,Ctrl+=,zoom:800:400:120,F12" --board
    expect zoom_board_alone "$(setting zoomboard writingZoom)" "" ) &
wait
[ ! -e "$work/failed" ]
