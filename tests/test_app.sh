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
    again back "[,[,g,a,Return,Ctrl+Return,$wait12,click:180:700,$wait12,z" --board
    expect linked_from "$(here back) $(gardens back)" '[[garden]]z beans' ) &
(   # A page dropped on the notes becomes a link.
    garden drop
    again drop "a,F12,drop:300:300:20261201-080000-aaaa,F12,b" --board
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
[ ! -e "$work/failed" ]
