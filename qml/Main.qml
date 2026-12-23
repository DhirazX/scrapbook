import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    width: 1100
    height: 760
    minimumWidth: 700
    minimumHeight: 420
    visible: true
    title: devBuild ? qsTr("scrapbook (dev)") : qsTr("scrapbook")
    color: Theme.paper

    required property bool devBuild
    required property string launchCommand // "board", "journal" or ""

    enum Section { Journal, Board, Calendar }
    property int section: Main.Journal
    property bool closeAnyway: false
    readonly property BoardView board: boardLoader.item as BoardView

    // The gear fades away while writing, until the mouse moves.
    property bool writing: false

    function go(to: int) {
        if (to === Main.Board)
            boardLoader.active = true
        section = to
        if (to !== Main.Calendar)
            Settings.lastSection = to === Main.Board ? "board" : "journal"
    }
    // Asked for on the command line, by this launch or a later one.
    function run(command: string) {
        if (command === "board") {
            go(Main.Board)
            board.newBoard()
        } else if (command === "journal") {
            go(Main.Journal)
            journal.controller.openToday()
        }
    }
    function flushAll(): bool {
        // Both always run; a problem in one must not leave the other unsaved.
        const journalSaved = journal.flush()
        const boardSaved = !board || board.flush()
        if (!journalSaved)
            go(Main.Journal)
        else if (!boardSaved)
            go(Main.Board)
        return journalSaved && boardSaved
    }

    Component.onCompleted: {
        if (launchCommand !== "")
            run(launchCommand)
        else if (Settings.startOn === Settings.StartBoard
                 || (Settings.startOn === Settings.LastUsed && Settings.lastSection === "board"))
            go(Main.Board)
    }
    onActiveChanged: {
        if (active) {
            journal.refresh()
            if (board)
                board.refresh()
        } else {
            journal.flush()
            if (board)
                board.save()
        }
    }
    onClosing: close => {
        if (!closeAnyway && !flushAll()) {
            close.accepted = false
            unsaved.show()
        }
    }

    HoverHandler {
        property point last
        onPointChanged: {
            const p = point.position
            if (Math.abs(p.x - last.x) + Math.abs(p.y - last.y) > 3) {
                last = p
                window.writing = false
            }
        }
    }

    Shortcut { sequence: "Ctrl+1"; onActivated: window.go(Main.Journal) }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.go(Main.Board) }
    Shortcut { sequence: "Ctrl+3"; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Ctrl+D"; enabled: window.section === Main.Journal; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Escape"; enabled: window.section === Main.Calendar; onActivated: window.go(Settings.lastSection === "board" ? Main.Board : Main.Journal) }
    Shortcut { sequences: [StandardKey.New]; onActivated: window.run("board") }
    Shortcut { sequence: "Ctrl+,"; onActivated: settings.show() }
    Shortcut { sequences: ["F1", "Ctrl+/"]; onActivated: shortcuts.show() }

    header: Item {
        id: nav
        height: 58
        // Dragged or clicked here, nothing reaches the page.
        readonly property bool roomy: width >= 900
        // The title goes in the middle, unless a narrow (say, tiled) window leaves no room there.
        readonly property real from: brand.x + brand.width + 8
        readonly property real to: sections.x - 8
        function place(size: real): real { return Math.max(from, Math.min((width - size) / 2, to - size)) }

        AbstractButton {
            id: brand
            anchors { left: parent.left; leftMargin: 18; verticalCenter: parent.verticalCenter }
            focusPolicy: Qt.TabFocus
            Accessible.name: qsTr("scrapbook, today's journal")
            onClicked: window.run("journal")
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            contentItem: Row {
                spacing: 9
                Logo { anchors.verticalCenter: parent.verticalCenter; size: 28 }
                InkText {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: nav.roomy
                    text: qsTr("scrapbook")
                    font.pixelSize: 24
                    color: brand.visualFocus ? Theme.accent : Theme.ink
                }
            }
        }

        // What is open, in the middle.
        Row {
            id: dayNav
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            visible: window.section === Main.Journal
            spacing: 2
            readonly property JournalController day: journal.controller
            IconButton {
                id: earlier
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "left"; iconSize: 20
                text: qsTr("Previous day (Alt+Left)")
                onClicked: { dayNav.day.step(-1); journal.focusEditor() }
            }
            TextButton {
                anchors.verticalCenter: parent.verticalCenter
                text: dayNav.day.title
                width: Math.max(0, Math.min(implicitWidth, nav.to - nav.from - 2 * (earlier.width + dayNav.spacing)))
                font.pixelSize: 21
                highlighted: true
                tip: qsTr("Calendar (Ctrl+D)")
                onClicked: window.go(Main.Calendar)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                // Keeps its place, so the date does not jump.
                opacity: enabled ? 1 : 0
                enabled: dayNav.day.canGoForward
                icon.name: "right"; iconSize: 20
                text: qsTr("Next day (Alt+Right)")
                onClicked: { dayNav.day.step(1); journal.focusEditor() }
            }
        }
        TextButton {
            id: boardName
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            visible: window.section === Main.Board
            width: Math.max(0, Math.min(implicitWidth, nav.to - nav.from))
            text: window.board ? window.board.library.name : ""
            font.pixelSize: 21
            highlighted: true
            tip: qsTr("All boards")
            onClicked: window.board.showBoards(boardName)
        }
        InkText {
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            visible: window.section === Main.Calendar
            text: qsTr("calendar")
            font.pixelSize: 21
            color: Theme.accent
        }

        Row {
            id: sections
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 4
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("journal"); tip: qsTr("Ctrl+1"); highlighted: window.section === Main.Journal; onClicked: window.go(Main.Journal) }
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("whiteboard"); tip: qsTr("Ctrl+2"); highlighted: window.section === Main.Board; onClicked: window.go(Main.Board) }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "calendar"; iconSize: 22
                highlighted: window.section === Main.Calendar
                text: qsTr("Calendar (Ctrl+3)")
                onClicked: window.go(Main.Calendar)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "search"; iconSize: 22
                text: qsTr("Search the journal (Ctrl+F)")
                onClicked: { window.go(Main.Journal); journal.openSearch() }
            }
        }

        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.rule }
    }

    JournalView {
        id: journal
        anchors.fill: parent
        enabled: window.section === Main.Journal // or typing elsewhere would reach the hidden entry
        visible: enabled
        onEdited: window.writing = true
    }

    // Both created the first time they are opened, then kept.
    Loader {
        id: boardLoader
        anchors.fill: parent
        active: false
        enabled: window.section === Main.Board
        visible: enabled
        sourceComponent: BoardView {
            Component.onCompleted: openLast()
        }
    }
    Loader {
        id: calendarLoader
        anchors.fill: parent
        active: false
        enabled: window.section === Main.Calendar
        visible: enabled
        onVisibleChanged: if (visible) { active = true; item.show() }
        sourceComponent: CalendarView {
            day: journal.controller.day
            today: journal.controller.today
            marked: journal.controller.daysWithEntries
            previewOf: day => journal.controller.preview(day)
            onPicked: day => { window.go(Main.Journal); journal.controller.open(day); journal.focusEditor() }
        }
    }

    IconButton {
        id: gear
        anchors { left: parent.left; bottom: parent.bottom; margins: 14 }
        icon.name: "gear"
        iconSize: 28
        text: qsTr("Settings (Ctrl+,)")
        opacity: window.writing && window.section === Main.Journal ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: 250 } }
        onClicked: settings.show()
    }

    function focusPage() {
        if (section === Main.Board)
            board.focusCanvas()
        else if (section === Main.Journal)
            journal.focusEditor()
        else
            calendarLoader.item.show()
    }

    // Built the first time they are opened, to keep startup fast.
    component Panel: Loader {
        active: false
        function show() { active = true; item.open() }
    }

    Panel {
        id: settings
        sourceComponent: SettingsPanel {
            parent: gear
            folderExists: path => Settings.folderExists(path)

            function change(what, folder) {
                if (!journal.flush() || (window.board && !window.board.flush())) {
                    folderMessageIsError = true
                    folderMessage = qsTr("Something could not be saved first, so nothing was changed.")
                    return
                }
                const before = what === "journal" ? Settings.journalFolder : Settings.boardsFolder
                const problem = what === "journal" ? Settings.changeJournalFolder(folder) : Settings.changeBoardsFolder(folder)
                folderMessageIsError = problem !== ""
                folderMessage = problem !== "" ? problem
                    : Settings.usedExistingFiles() ? qsTr("That folder already had files, so you now see those. Nothing was copied; anything newer is still in %1").arg(before)
                    : qsTr("Done. The old folder was left as it was.")
            }
            onJournalFolderPicked: folder => change("journal", folder)
            onBoardsFolderPicked: folder => change("boards", folder)
            property bool shortcutsNext: false // opened once this has let go of the keyboard
            onShortcutsWanted: { shortcutsNext = true; close() }
            onClosed: {
                window.focusPage()
                if (shortcutsNext) {
                    shortcutsNext = false
                    shortcuts.show()
                }
            }
        }
    }

    Panel {
        id: shortcuts
        sourceComponent: ShortcutsPanel {
            parent: window.contentItem
            onClosed: window.focusPage()
        }
    }

    Panel {
        id: unsaved
        sourceComponent: Popup {
            parent: window.contentItem
            anchors.centerIn: parent
            modal: true
            focus: true
            padding: 24
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }
            contentItem: Column {
                spacing: 14
                InkText {
                    text: qsTr("Something here could not be saved.\nClosing now loses the unsaved changes.")
                    font.pixelSize: 20
                }
                Row {
                    spacing: 20
                    TextButton { highlighted: true; text: qsTr("go back"); onClicked: unsaved.item.close() }
                    TextButton { text: qsTr("close without saving"); onClicked: { window.closeAnyway = true; window.close() } }
                }
            }
        }
    }
}
