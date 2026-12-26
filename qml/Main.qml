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

    enum Section { Pages, Journal, Calendar, Options }
    property int section: Main.Pages
    property int cameFrom: Main.Pages // where the settings lead back to
    property bool closeAnyway: false
    readonly property PageView page: pageLoader.item as PageView

    // The sidebar moves the page aside. Where there is no room for both it lies over the
    // page instead, and only while it is being used: such a window never starts out covered.
    readonly property bool floating: width < 1000
    property bool drawer: false
    readonly property bool sidebarOpen: floating ? drawer : Settings.sidebarOpen
    readonly property bool covered: floating && drawer
    property bool sliding: false // only when asked to, not when the window changes size
    property real sidebarShown: sidebarOpen ? 1 : 0
    Behavior on sidebarShown { enabled: window.sliding; NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }
    onFloatingChanged: { drawer = false; Qt.callLater(recoverFocus) }
    onSidebarOpenChanged: if (sidebarOpen && drawn) fillSidebar()

    function slideSidebar(open: bool) {
        sliding = true
        if (floating)
            drawer = open
        else
            Settings.sidebarOpen = open
        sliding = false
    }
    function openSidebar(withKeys: bool) {
        fillSidebar()
        if (!sidebarOpen) {
            if (page)
                page.refresh() // other programs may have changed something
            slideSidebar(true)
        }
        if (withKeys || covered)
            sidebar.item.focusList()
    }
    function closeSidebar() {
        const hadKeys = covered || sidebar.activeFocus
        slideSidebar(false)
        if (hadKeys)
            focusPage()
    }
    function uncover() { if (covered) closeSidebar() }

    // The page comes first; what is in the sidebar follows once that is on screen.
    property bool drawn: false
    Connections { target: window; enabled: !window.drawn; function onFrameSwapped() { window.drawn = true; soon.start() } }
    Timer { id: soon; interval: 1; onTriggered: if (window.sidebarOpen) window.fillSidebar() }
    function fillSidebar() {
        pageLoader.active = true // has the list
        sidebar.active = true
    }

    function go(to: int) {
        uncover()
        if (to === Main.Pages)
            pageLoader.active = true
        const already = section === to
        section = to
        if (already && sidebar.activeFocus) // no change that would bring the keyboard along
            focusPage()
    }
    // Asked for on the command line, by this launch or a later one.
    function run(command: string) {
        // Or a popup would stay on top, with the keys going to the page behind it.
        for (const panel of [search, shortcuts, unsaved]) {
            if (panel.item)
                panel.item.close()
        }
        if (sidebar.item)
            sidebar.item.closePopups()
        uncover()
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

    Shortcut { sequence: "Ctrl+1"; onActivated: window.go(Main.Pages) }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.go(Main.Journal) }
    Shortcut { sequence: "Ctrl+3"; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Ctrl+D"; enabled: window.section === Main.Journal; onActivated: window.go(Main.Calendar) }
    Shortcut { sequence: "Ctrl+T"; enabled: window.section !== Main.Journal; onActivated: window.run("journal") }
    Shortcut { sequence: "Escape"; enabled: window.section === Main.Calendar && !sidebar.activeFocus; onActivated: window.go(Main.Journal) }
    Shortcut { sequence: "Escape"; enabled: window.section === Main.Options && !window.covered && !sidebar.activeFocus; onActivated: window.closeSettings() }
    Shortcut { sequences: [StandardKey.New]; onActivated: window.run("board") }
    Shortcut { sequence: "Ctrl+B"; onActivated: if (window.sidebarOpen) window.closeSidebar(); else window.openSidebar(false) }
    Shortcut { sequence: "Ctrl+P"; onActivated: window.openSidebar(true) }
    Shortcut { sequence: "F2"; enabled: window.section === Main.Pages && nameButton.enabled && !sidebar.activeFocus; onActivated: nameField.begin() }
    Shortcut { sequences: [StandardKey.Find, "Ctrl+K"]; onActivated: window.openSearch() }
    Shortcut { sequence: "Ctrl+,"; onActivated: window.openSettings() }
    Shortcut { sequences: ["F1", "Ctrl+/"]; onActivated: { window.uncover(); shortcuts.show() } }

    header: Item {
        id: nav
        height: 58
        // Dragged or clicked here, nothing reaches the page.
        readonly property bool roomy: width >= 900
        // The title goes in the middle, unless a narrow (say, tiled) window leaves no room there.
        readonly property real from: brand.x + brand.width + 8
        readonly property real to: sections.x - 8
        function place(size: real): real { return Math.max(from, Math.min((width - size) / 2, to - size)) }

        Rectangle { anchors.fill: parent; color: Theme.sidebar }

        // Using anything else up here puts a floating sidebar away.
        PointHandler { onActiveChanged: if (active && !sidebarButton.contains(sidebarButton.mapFromItem(nav, point.position))) window.uncover() }

        IconButton {
            id: sidebarButton
            anchors { left: parent.left; leftMargin: 10; verticalCenter: parent.verticalCenter }
            icon.name: "sidebar"; iconSize: 24
            text: window.sidebarOpen ? qsTr("Close the sidebar (Ctrl+B)") : qsTr("Open the sidebar (Ctrl+B)")
            onClicked: if (window.sidebarOpen) window.closeSidebar(); else window.openSidebar(false)
        }
        AbstractButton {
            id: brand
            anchors { left: sidebarButton.right; leftMargin: 8; verticalCenter: parent.verticalCenter }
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
                    font { family: Theme.drawingFamily; pixelSize: 24 } // part of the logo, whatever the font
                    color: brand.visualFocus ? Theme.accent : Theme.ink
                }
            }
        }

        // What is open, in the middle.
        Row {
            id: dayNav
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            // The day is at the top of the sheet; this stands in for it once that is out of sight.
            visible: window.section === Main.Journal && opacity > 0
            enabled: journal.titleGone
            opacity: journal.titleGone ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 160 } }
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
                font.pixelSize: Theme.px(21)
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
                readonly property real room: nav.to - nav.from - 3 * (older.width + pageNav.spacing)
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
                    font.pixelSize: Theme.px(21)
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
                    font { family: Theme.family; pixelSize: Theme.px(21) }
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
                opacity: enabled ? 1 : 0
                enabled: pageNav.library !== null && pageNav.library.hasNewer
                icon.name: "right"; iconSize: 20
                text: qsTr("Newer page (Alt+Right)")
                onClicked: window.page.step(1)
            }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: !window.sidebarOpen // which has one of its own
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
            font.pixelSize: Theme.px(21)
            color: Theme.accent
        }

        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: nav.place(width)
            visible: window.section === Main.Options
            spacing: 2
            IconButton {
                id: back
                anchors.verticalCenter: parent.verticalCenter
                icon.name: "left"; iconSize: 20
                text: qsTr("Back (Esc)")
                onClicked: window.closeSettings()
            }
            InkText { anchors.verticalCenter: parent.verticalCenter; rightPadding: back.width; text: qsTr("settings"); font.pixelSize: Theme.px(21); color: Theme.accent }
        }

        Row {
            id: sections
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 4
            // What the page shows. One choice, so one thing to press.
            Rectangle {
                id: sides
                anchors.verticalCenter: parent.verticalCenter
                visible: window.section === Main.Pages && window.page !== null
                width: choices.width + 4
                height: choices.height + 4
                radius: 9
                color: "transparent"
                border.color: Theme.rule
                component Side: IconButton {
                    required property int shows
                    padding: 3
                    leftPadding: 6
                    rightPadding: 6
                    iconSize: 20
                    highlighted: window.page !== null && window.page.shownSides === shows
                    onClicked: window.page.choose(shows)
                    background: Rectangle { radius: 7; color: Theme.selection; visible: parent.highlighted }
                }
                Row {
                    id: choices
                    anchors.centerIn: parent
                    Side { shows: Settings.WritingOnly; icon.name: "writing"; text: qsTr("Only the writing (Ctrl+\\)") }
                    Side { shows: Settings.Both; icon.name: "page"; text: qsTr("Writing and whiteboard (Ctrl+\\)") }
                    Side {
                        shows: Settings.DrawingOnly; icon.name: "drawing"; text: qsTr("Only the whiteboard (Ctrl+\\)")
                        Rectangle { // there is something on the hidden whiteboard
                            visible: window.page !== null && window.page.boardHidden && !window.page.library.document.empty
                            x: parent.width - width - 2; y: 2
                            width: 6; height: 6; radius: 3
                            color: Theme.accent
                        }
                    }
                }
            }
            Item { visible: sides.visible; width: nav.roomy ? 8 : 0; height: 1 }
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("pages"); tip: qsTr("Ctrl+1"); highlighted: window.section === Main.Pages; onClicked: window.go(Main.Pages) }
            TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("journal"); tip: qsTr("Ctrl+2"); highlighted: window.section === Main.Journal || window.section === Main.Calendar; onClicked: window.go(Main.Journal) }
            IconButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: window.section === Main.Journal || window.section === Main.Calendar
                icon.name: "calendar"; iconSize: 22
                highlighted: window.section === Main.Calendar
                text: qsTr("Calendar (Ctrl+D)")
                onClicked: window.go(Main.Calendar)
            }
        }

        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.rule }
    }

    component FadeIn: NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 170; easing.type: Easing.OutQuad }

    // What is open. Nothing in it gets keys while the sidebar lies over it.
    Item {
        id: stage
        anchors { fill: parent; leftMargin: window.floating ? 0 : Math.round(sidePanel.width * window.sidebarShown) }
        enabled: !window.covered

        JournalView {
            id: journal
            anchors.fill: parent
            enabled: window.section === Main.Journal // or typing elsewhere would reach the hidden entry
            visible: window.section === Main.Journal
            onVisibleChanged: if (visible) journalIn.restart()
            onCalendarWanted: window.go(Main.Calendar)
            FadeIn { id: journalIn; target: journal }
        }

        // Both created the first time they are opened, then kept.
        Loader {
            id: pageLoader
            anchors.fill: parent
            active: false
            enabled: window.section === Main.Pages
            visible: window.section === Main.Pages
            onVisibleChanged: if (visible) Qt.callLater(pagesIn.restart)
            FadeIn { id: pagesIn; target: pageLoader }
            sourceComponent: PageView {
                Component.onCompleted: { openLast(); focusNotes() }
            }
        }
        Loader {
            id: calendarLoader
            anchors.fill: parent
            active: false
            enabled: window.section === Main.Calendar
            visible: window.section === Main.Calendar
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
        Loader {
            id: settingsLoader
            anchors.fill: parent
            active: false
            enabled: window.section === Main.Options
            visible: window.section === Main.Options
            onVisibleChanged: if (visible) { active = true; item.show(); settingsIn.restart() }
            FadeIn { id: settingsIn; target: settingsLoader }
            sourceComponent: SettingsView {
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
                onShortcutsWanted: shortcuts.show()
            }
        }
    }

    Rectangle {
        anchors.fill: parent
        visible: opacity > 0
        opacity: window.floating ? window.sidebarShown : 0
        color: Qt.alpha(Theme.dark ? "#000000" : Theme.ink, Theme.dark ? 0.4 : 0.16)
        MouseArea { anchors.fill: parent; enabled: window.covered; acceptedButtons: Qt.AllButtons; onPressed: window.closeSidebar(); onWheel: wheel => wheel.accepted = true }
    }
    Rectangle {
        id: sidePanel
        width: 240
        height: parent.height
        x: Math.round(-width * (1 - window.sidebarShown))
        visible: window.sidebarShown > 0
        color: Theme.sidebar
        Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.rule }
        Loader {
            id: sidebar
            anchors { fill: parent; rightMargin: 1 }
            active: false
            enabled: window.sidebarOpen
            onLoaded: if (window.sidebarShown === 1) sidebarIn.restart()
            FadeIn { id: sidebarIn; target: sidebar }
            sourceComponent: Sidebar {
                page: window.page
                openPage: window.section === Main.Pages && window.page ? window.page.library.boardId : ""
                openDay: window.section === Main.Journal ? journal.controller.day : ""
                inCalendar: window.section === Main.Calendar
                inSettings: window.section === Main.Options
                today: journal.controller.today
                marked: journal.controller.daysWithEntries
                onPagePicked: id => { window.go(Main.Pages); window.page.openPage(id) }
                onPageMade: { window.go(Main.Pages); window.page.focusNotes() }
                onDayPicked: day => { window.go(Main.Journal); journal.controller.open(day); journal.focusEditor() }
                onNewWanted: window.run("board")
                onSearchWanted: window.openSearch()
                onCalendarWanted: window.go(Main.Calendar)
                onSettingsWanted: window.openSettings()
                onFinished: if (window.covered) window.closeSidebar(); else window.focusPage()
                onPageDragged: window.uncover() // to where it can be dropped
            }
        }
    }

    function openSettings() {
        uncover()
        if (section === Main.Options) {
            closeSettings()
            return
        }
        cameFrom = section
        go(Main.Options)
    }
    function closeSettings() {
        go(cameFrom)
        focusPage()
    }
    // After the window changed size and took the sidebar away while it had the keyboard.
    function recoverFocus() {
        const at = activeFocusItem
        if (!at || !at.enabled || !at.parent) // the last is the window itself: nothing has it
            focusPage()
    }

    function focusPage() {
        if (covered)
            sidebar.item.focusList()
        else if (section === Main.Pages)
            page.refocus()
        else if (section === Main.Journal)
            journal.focusEditor()
        else if (section === Main.Calendar)
            calendarLoader.item.show()
        else
            settingsLoader.item.forceActiveFocus()
    }

    function openSearch() {
        uncover()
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
                    font.pixelSize: Theme.px(20)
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
