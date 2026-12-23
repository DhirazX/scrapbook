import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    width: 1240
    height: 800
    minimumWidth: 700
    minimumHeight: 420
    visible: true
    title: devBuild ? qsTr("scrapbook (dev)") : qsTr("scrapbook")
    color: Theme.paper

    required property bool devBuild
    required property string launchCommand // "board" (a new page), "journal" or ""

    enum Section { Pages, Journal, Calendar }
    property int section: Main.Pages
    property bool closeAnyway: false
    readonly property PageView page: pageLoader.item as PageView

    // The gear fades away while writing, until the mouse moves.
    property bool writing: false

    function go(to: int) {
        if (to === Main.Pages)
            pageLoader.active = true
        section = to
    }
    // Asked for on the command line, by this launch or a later one.
    function run(command: string) {
        // Or a popup would stay on top, with the keys going to the page behind it.
        for (const panel of [search, settings, shortcuts, unsaved]) {
            if (panel.item)
                panel.item.close()
        }
        if (page)
            page.closePopups()
        if (command === "board") {
            go(Main.Pages)
            page.newPage()
        } else if (command === "journal") {
            go(Main.Journal)
            journal.controller.openToday()
        }
    }
    function flushAll(): bool {
        // Both always run; a problem in one must not leave the other unsaved.
        const journalSaved = journal.flush()
        const pageSaved = !page || page.flush()
        if (!journalSaved)
            go(Main.Journal)
        else if (!pageSaved)
            go(Main.Pages)
        return journalSaved && pageSaved
    }

    Component.onCompleted: {
        if (launchCommand !== "")
            run(launchCommand)
        else if (Settings.startOn === Settings.StartJournal)
            go(Main.Journal)
        else if (Settings.startOn === Settings.StartBoard)
            run("board")
        else
            go(Main.Pages)
    }
    onActiveChanged: {
        if (active) {
            journal.refresh()
            if (page)
                page.refresh()
        } else {
            journal.flush()
            if (page)
                page.save()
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

    Shortcut { sequence: "Ctrl+1"; onActivated: window.go(Main.Pages) }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.go(Main.Journal) }
    Shortcut { sequence: "Ctrl+3"; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Ctrl+D"; enabled: window.section === Main.Journal; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Ctrl+T"; enabled: window.section !== Main.Journal; onActivated: window.run("journal") }
    Shortcut { sequence: "Escape"; enabled: window.section === Main.Calendar; onActivated: window.go(Main.Journal) }
    Shortcut { sequences: [StandardKey.New]; onActivated: window.run("board") }
    Shortcut { sequence: "Ctrl+P"; enabled: window.section === Main.Pages; onActivated: window.page.showPages(pageName) }
    Shortcut { sequence: "F2"; enabled: window.section === Main.Pages && nameButton.enabled; onActivated: nameField.begin() }
    Shortcut { sequences: [StandardKey.Find, "Ctrl+K"]; onActivated: window.openSearch() }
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
            Accessible.name: qsTr("scrapbook, pages")
            onClicked: window.go(Main.Pages)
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
        Row {
            id: pageNav
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            visible: window.section === Main.Pages && window.page !== null
            spacing: 2
            readonly property BoardLibrary library: window.page ? window.page.library : null
            IconButton {
                id: older
                anchors.verticalCenter: parent.verticalCenter
                opacity: enabled ? 1 : 0
                enabled: pageNav.library !== null && pageNav.library.hasOlder
                icon.name: "left"; iconSize: 20
                text: qsTr("Older page (Alt+Left)")
                onClicked: window.page.step(-1)
            }
            Item {
                id: pageName
                readonly property real room: nav.to - nav.from - 5 * (older.width + pageNav.spacing)
                anchors.verticalCenter: parent.verticalCenter
                height: nameButton.height
                width: Math.max(0, Math.min(room, nameField.visible ? Math.max(200, nameField.contentWidth + 28) : nameButton.implicitWidth))
                Behavior on width { enabled: nameField.visible; NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
                TextButton {
                    id: nameButton
                    width: parent.width
                    visible: !nameField.visible
                    enabled: window.page !== null && window.page.library.editable
                    text: pageNav.library ? pageNav.library.name : ""
                    font.pixelSize: 21
                    highlighted: true
                    tip: qsTr("Rename (F2)")
                    onClicked: nameField.begin()
                }
                TextField {
                    id: nameField
                    property string renaming // the page this name is for, whatever is opened meanwhile
                    visible: false
                    anchors { fill: parent; topMargin: 1; bottomMargin: 1 }
                    padding: 5
                    leftPadding: 8
                    verticalAlignment: Text.AlignVCenter
                    font { family: Theme.family; pixelSize: 21 }
                    color: Theme.ink
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.ink
                    maximumLength: 120
                    background: Rectangle { radius: 7; color: Theme.card; border.color: Theme.accent }
                    function begin() {
                        renaming = pageNav.library.boardId
                        text = pageNav.library.name
                        visible = true
                        forceActiveFocus()
                        selectAll()
                    }
                    function end(keep: bool) {
                        if (!visible)
                            return
                        const hadFocus = activeFocus
                        const wanted = text.trim()
                        const page = window.page
                        visible = false // first, so that losing focus does not end it again
                        const before = renaming === page.library.boardId ? page.library.name : ""
                        if (keep && wanted !== "" && wanted !== before)
                            page.library.rename(renaming, wanted)
                        if (hadFocus)
                            page.refocus()
                    }
                    onAccepted: end(true)
                    onActiveFocusChanged: if (!activeFocus) end(true)
                    Keys.onEscapePressed: end(false)
                }
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "down"; iconSize: 18
                text: qsTr("All pages (Ctrl+P)")
                onClicked: window.page.showPages(pageName)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                opacity: enabled ? 1 : 0
                enabled: pageNav.library !== null && pageNav.library.hasNewer
                icon.name: "right"; iconSize: 20
                text: qsTr("Newer page (Alt+Right)")
                onClicked: window.page.step(1)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "plus"; iconSize: 20
                text: qsTr("New page (Ctrl+N)")
                onClicked: window.run("board")
            }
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
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("pages"); tip: qsTr("Ctrl+1"); highlighted: window.section === Main.Pages; onClicked: window.go(Main.Pages) }
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("journal"); tip: qsTr("Ctrl+2"); highlighted: window.section !== Main.Pages; onClicked: window.go(Main.Journal) }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: window.section !== Main.Pages
                icon.name: "calendar"; iconSize: 22
                highlighted: window.section === Main.Calendar
                text: qsTr("Calendar (Ctrl+D)")
                onClicked: window.go(Main.Calendar)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "search"; iconSize: 22
                text: qsTr("Search (Ctrl+F)")
                onClicked: window.openSearch()
            }
        }

        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.rule }
    }

    component FadeIn: NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 170; easing.type: Easing.OutQuad }

    JournalView {
        id: journal
        anchors.fill: parent
        enabled: window.section === Main.Journal // or typing elsewhere would reach the hidden entry
        visible: enabled
        onVisibleChanged: if (visible) journalIn.restart()
        FadeIn { id: journalIn; target: journal }
        onEdited: window.writing = true
    }

    // Both created the first time they are opened, then kept.
    Loader {
        id: pageLoader
        anchors.fill: parent
        active: false
        enabled: window.section === Main.Pages
        visible: enabled
        onVisibleChanged: if (visible) Qt.callLater(pagesIn.restart)
        FadeIn { id: pagesIn; target: pageLoader }
        sourceComponent: PageView {
            Component.onCompleted: { openLast(); focusNotes() }
            onEdited: window.writing = true
        }
    }
    Loader {
        id: calendarLoader
        anchors.fill: parent
        active: false
        enabled: window.section === Main.Calendar
        visible: enabled
        onVisibleChanged: if (visible) { active = true; item.show(); calendarIn.restart() }
        FadeIn { id: calendarIn; target: calendarLoader }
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
        opacity: window.writing && window.section !== Main.Calendar ? 0 : 1
        Behavior on opacity { NumberAnimation { duration: 250 } }
        onClicked: settings.show()
    }

    function focusPage() {
        if (section === Main.Pages)
            page.refocus()
        else if (section === Main.Journal)
            journal.focusEditor()
        else
            calendarLoader.item.show()
    }

    function openSearch() {
        // What is on screen should be found too. Problems with saving show on their own.
        journal.flush()
        if (page)
            page.save()
        search.show()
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
                if (!journal.flush() || (window.page && !window.page.flush())) {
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
        id: search
        sourceComponent: SearchPanel {
            parent: window.contentItem
            openPage: window.page ? window.page.library.boardId : ""
            onClosed: window.focusPage()
            onPagePicked: (id, position, length) => { window.go(Main.Pages); window.page.show(id, position, length) }
            onDayPicked: (day, position, length) => { window.go(Main.Journal); journal.show(day, position, length) }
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
            enter: PopIn {}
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
