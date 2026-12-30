import QtQuick
import QtQuick.Controls.Basic

// The way around: every page, the last few days of the journal, and the settings.
// Days are only named here; what was written on them stays in the journal.
FocusScope {
    id: bar

    property PageView page: null
    property string openPage: "" // what is on screen, to mark it; one of these at a time
    property string openDay: ""
    property bool inCalendar: false
    property bool inSettings: false
    property string fileName: "" // of a text file that is open, if any
    property bool inFile: false
    required property string today // "yyyy-MM-dd"
    required property list<string> marked // days with an entry
    readonly property BoardLibrary library: page ? page.library : null

    signal pagePicked(string id)
    signal pageMade() // by duplicating; it is open already
    signal dayPicked(string day)
    signal newWanted()
    signal searchWanted()
    signal calendarWanted()
    signal settingsWanted()
    signal fileWanted() // the one that is open
    signal openWanted() // another
    signal exportWanted(string id)
    signal finished() // done here; the keyboard belongs to the page again
    signal pageDragged() // out of the list

    // On the open page's row, so that Up, Return is the one above it.
    function focusList() {
        if (list.count === 0) {
            newRow.forceActiveFocus()
            return
        }
        list.currentIndex = Math.max(0, pages.rowOf(library.boardId))
        list.positionViewAtIndex(list.currentIndex, ListView.Contain)
        list.forceActiveFocus()
    }
    function closePopups() { if (menu.item) menu.item.close() }

    // In a low window the pages need the room more; the calendar has the other days.
    readonly property bool low: height < 440
    onLowChanged: if (low && (yesterdayRow.activeFocus || earlierRow.activeFocus)) todayRow.forceActiveFocus()

    property string problem: ""
    onOpenPageChanged: { problem = ""; Qt.callLater(reveal) }
    function reveal() {
        const row = pages.rowOf(openPage)
        if (row >= 0)
            list.positionViewAtIndex(row, ListView.Contain)
    }
    onEnabledChanged: if (!enabled) { renaming = ""; closePopups() }

    property string renaming: "" // the id of the page whose name is being changed
    property bool byKeys: false // where the keyboard goes after renaming
    onRenamingChanged: if (library) library.holdList = renaming !== ""
    function rename(id: string) {
        byKeys = list.activeFocus
        problem = ""
        renaming = id
    }
    // Not in the row, which may be made anew when the list changes, and could then not go on.
    function renamed(id: string, name: string, hadFocus: bool) {
        renaming = "" // first, so that losing focus does not end it again
        pages.follow = byKeys
        if (name !== "")
            problem = page.rename(id, name)
        pages.follow = true
        if (!hadFocus)
            return // it went elsewhere already, and stays there
        if (byKeys)
            list.forceActiveFocus()
        else
            finished()
    }
    function pin(id: string, pinned: bool) {
        problem = Settings.setPinned(id, pinned)
        list.currentIndex = pages.rowOf(id) // it goes along, so that it can be put back
    }
    function duplicate(id: string) {
        problem = page.duplicate(id)
        if (problem === "")
            pageMade()
    }
    property real lastTrash: 0
    function trash(id: string) {
        // The next row slides under the pointer; a double click must not take it too.
        if (Date.now() - lastTrash < 700)
            return
        lastTrash = Date.now()
        problem = page.trash(id)
        if (problem === "") {
            Settings.setPinned(id, false)
            Settings.setSides(id, Settings.Both)
        }
    }

    onTodayChanged: if (renaming === "") pages.update() // else after that, or the name being typed would go
    PageList {
        id: pages
        library: bar.library
        pinned: Settings.pinnedPages
        // A page that moves to another group is taken out of the list and put back. The keyboard
        // goes with it, or the next key would be for whichever page took its place.
        property bool follow: true // not after the mouse, or the list would scroll away from it
        property string at: ""
        onAboutToUpdate: at = follow && (list.activeFocus || menu.open) && list.currentItem ? (list.currentItem as PageRow).boardId : ""
        onUpdated: if (at !== "" && rowOf(at) >= 0) list.currentIndex = rowOf(at)
    }

    Keys.onEscapePressed: finished()

    // Nothing here falls through to the page beneath.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    component Back: Rectangle {
        property bool open: false
        property bool lit: false
        property bool marked: false // by the keyboard
        radius: 8
        color: open ? Theme.selection : Qt.alpha(Theme.ink, lit || marked ? 0.06 : 0)
        Behavior on color { ColorAnimation { duration: 140 } }
        border.width: marked ? 1 : 0
        border.color: Theme.faint
    }
    component Heading: InkText {
        leftPadding: 12
        topPadding: 12
        bottomPadding: 3
        color: Theme.faint
        font.pixelSize: Theme.px(14)
    }
    component Entry: AbstractButton {
        id: entry
        property bool open: false
        property bool dotted: false
        property string tip
        property Item above: null // where the arrow keys lead; null is the list
        property Item below: null
        width: parent ? parent.width : 0
        height: 34
        leftPadding: 12
        rightPadding: 12
        focusPolicy: Qt.TabFocus
        Accessible.name: text
        background: Back { open: entry.open; lit: entry.hovered; marked: entry.activeFocus }
        contentItem: Item {
            SketchIcon {
                id: sign
                anchors.verticalCenter: parent.verticalCenter
                visible: name !== ""
                name: entry.icon.name
                size: 20
                color: entry.open || entry.hovered || entry.activeFocus ? Theme.accent : Theme.faint
            }
            InkText {
                anchors { left: parent.left; leftMargin: sign.visible ? 30 : 0; right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
                text: entry.text
                elide: Text.ElideRight
                font.pixelSize: Theme.px(17)
            }
            Rectangle {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                visible: entry.dotted
                width: 6; height: 6; radius: 3
                color: Theme.accent
                opacity: 0.75
            }
        }
        Keys.onUpPressed: above ? above.forceActiveFocus() : list.enter(false)
        Keys.onDownPressed: below ? below.forceActiveFocus() : list.enter(true)
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Hint { beside: true; text: entry.tip }
    }

    Column {
        id: top
        anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8 }
        Entry { id: newRow; icon.name: "plus"; text: qsTr("new page"); tip: Theme.key("new_page"); above: newRow; below: searchRow; onClicked: bar.newWanted()
            IconButton {
                anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
                icon.name: "folder"; iconSize: 20
                text: Theme.withKey(qsTr("Open a text file"), "open_file")
                onClicked: bar.openWanted()
            }
        }
        Entry { id: searchRow; icon.name: "search"; text: qsTr("search"); tip: Theme.key("search"); above: newRow; below: fileRow.visible ? fileRow : null; onClicked: bar.searchWanted() }
        Entry { id: fileRow; visible: bar.fileName !== ""; icon.name: "text"; text: bar.fileName; open: bar.inFile; above: searchRow; onClicked: bar.fileWanted() }
    }

    ListView {
        id: list
        anchors { left: parent.left; right: parent.right; top: top.bottom; bottom: notice.visible ? notice.top : journalPart.top; leftMargin: 8; rightMargin: 8; topMargin: 2 }
        focus: true
        clip: true
        model: pages
        reuseItems: true
        interactive: bar.renaming === "" // a row that scrolls away would take the name with it
        acceptedButtons: Qt.NoButton // the mouse picks pages up; the wheel still scrolls
        boundsBehavior: Flickable.StopAtBounds
        highlightMoveDuration: 0
        section.property: "group"
        // Not a required property: Qt uses headings again without changing those, and
        // "yesterday" would stay above a page that was just written on.
        section.delegate: Heading { text: section }
        ScrollBar.vertical: ScrollBar {}
        SmoothScroll { flick: list; bar: list.ScrollBar.vertical }

        function enter(first: bool) {
            if (count === 0) {
                (first ? todayRow : fileRow.visible ? fileRow : searchRow).forceActiveFocus()
                return
            }
            currentIndex = first ? 0 : count - 1
            forceActiveFocus()
        }
        Keys.onUpPressed: if (currentIndex > 0) decrementCurrentIndex(); else (fileRow.visible ? fileRow : searchRow).forceActiveFocus()
        Keys.onDownPressed: if (currentIndex < count - 1) incrementCurrentIndex(); else todayRow.forceActiveFocus()
        Keys.onPressed: event => {
            const row = currentItem as PageRow
            if (!row)
                return
            event.accepted = true
            // The wheel may have left it out of sight.
            if (event.key === Qt.Key_F2 || event.key === Qt.Key_Delete || event.key === Qt.Key_Menu || event.key === Qt.Key_F10)
                list.positionViewAtIndex(list.currentIndex, ListView.Contain)
            if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter)
                row.clicked()
            else if (event.key === Qt.Key_F2 && row.readable)
                bar.rename(row.boardId)
            else if (event.key === Qt.Key_Delete)
                menu.show(row, row.width / 2, row.height, true) // Return there confirms it
            else if (event.key === Qt.Key_Menu || (event.key === Qt.Key_F10 && (event.modifiers & Qt.ShiftModifier)))
                menu.show(row, row.width / 2, row.height, false)
            else
                event.accepted = false
        }

        delegate: PageRow {}
    }

    component PageRow: AbstractButton {
        id: row
        required property string boardId
        required property string name
        required property string about
        required property bool readable
        required property bool pinned
        required property bool fresh
        readonly property bool editing: bar.renaming === boardId
        width: ListView.view ? ListView.view.width : 0
        height: 34
        leftPadding: 12
        rightPadding: over.hovered && !editing ? 34 : 10
        focusPolicy: Qt.NoFocus
        Accessible.name: name
        onClicked: bar.pagePicked(boardId)

        HoverHandler { id: over; cursorShape: Qt.PointingHandCursor }
        TapHandler { acceptedButtons: Qt.RightButton; onTapped: point => menu.show(row, point.position.x, point.position.y, false) }
        Hint {
            beside: true
            text: (label.truncated ? row.name + "\n" : "") + row.about
            wanted: !row.editing && !lift.active && !menu.open
        }
        background: Back {
            open: row.boardId === bar.openPage
            lit: over.hovered
            marked: row.ListView.isCurrentItem && list.activeFocus
        }
        contentItem: InkText {
            id: label
            visible: !row.editing
            verticalAlignment: Text.AlignVCenter
            text: row.name
            elide: Text.ElideRight
            font.pixelSize: Theme.px(17)
            color: row.readable ? Theme.ink : Theme.faint
        }
        Loader {
            anchors { right: parent.right; rightMargin: 2; verticalCenter: parent.verticalCenter }
            active: over.hovered && !row.editing
            sourceComponent: IconButton {
                icon.name: "more"; iconSize: 18
                Accessible.name: qsTr("More")
                onClicked: menu.show(row, row.width - 24, row.height, false)
            }
        }
        Loader {
            anchors { fill: parent; margins: 1 }
            active: row.editing
            sourceComponent: TextField {
                Component.onCompleted: { text = row.name; selectAll(); forceActiveFocus() }
                leftPadding: 10
                topPadding: 0
                bottomPadding: 0
                verticalAlignment: Text.AlignVCenter
                font { family: Theme.family; pixelSize: Theme.px(17) }
                color: Theme.ink
                selectionColor: Theme.selection
                selectedTextColor: Theme.ink
                maximumLength: 120
                background: Rectangle { radius: 7; color: Theme.card; border.color: Theme.accent }
                function end(keep: bool) {
                    if (!row.editing)
                        return
                    const hadFocus = activeFocus, wanted = text.trim(), id = row.boardId, before = row.name
                    bar.renamed(id, keep && wanted !== before ? wanted : "", hadFocus)
                }
                onAccepted: end(true)
                onActiveFocusChanged: if (!activeFocus) end(true)
                Keys.onEscapePressed: end(false)
            }
        }

        // Picked up to be dropped into the notes as a link.
        Drag.dragType: Drag.Automatic
        Drag.supportedActions: Qt.CopyAction
        DragHandler {
            id: lift
            target: null
            enabled: !row.editing && row.readable
            onActiveChanged: if (active) row.grabToImage(picture => row.lifted(picture))
        }
        function lifted(picture) {
            if (!lift.active)
                return // let go already
            Drag.imageSource = picture.url
            Drag.hotSpot = lift.centroid.pressPosition
            Drag.mimeData = { "application/x-scrapbook-page": boardId, "text/plain": "[[" + name + "]]" }
            bar.pageDragged()
            Drag.active = true // returns when it has been dropped
        }
    }

    InkText {
        id: notice
        anchors { left: parent.left; right: parent.right; bottom: journalPart.top; leftMargin: 20; rightMargin: 16 }
        visible: text !== ""
        text: bar.problem !== "" ? bar.problem : list.count === 0 && bar.library ? qsTr("Pages you write or draw on show up here.") : ""
        height: visible ? implicitHeight : 0
        maximumLineCount: bar.low ? 3 : 8
        elide: Text.ElideRight
        wrapMode: Text.Wrap
        font.pixelSize: Theme.px(15)
        color: bar.problem !== "" ? Theme.accent : Theme.faint
    }

    Column {
        id: journalPart
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 8 }

        // At noon, so that no time zone can shift it.
        function dayBefore(n: int): date {
            return new Date(Number(bar.today.slice(0, 4)), Number(bar.today.slice(5, 7)) - 1, Number(bar.today.slice(8)) - n, 12)
        }
        component Day: Entry {
            property int ago: 0
            readonly property date when: journalPart.dayBefore(ago)
            readonly property string day: Qt.formatDate(when, "yyyy-MM-dd")
            text: ago === 0 ? qsTr("Today") : Qt.locale().toString(when, "dddd")
            open: day === bar.openDay
            dotted: bar.marked.includes(day)
            Accessible.description: dotted ? qsTr("has an entry") : ""
            onClicked: bar.dayPicked(day)
        }

        Rectangle { width: parent.width; height: 1; color: Theme.rule }
        Heading { text: qsTr("journal"); topPadding: 8 }
        Day { id: todayRow; ago: 0; below: bar.low ? calendarRow : yesterdayRow; tip: Theme.key("today") }
        Day { id: yesterdayRow; ago: 1; visible: !bar.low; above: todayRow; below: earlierRow }
        Day { id: earlierRow; ago: 2; visible: !bar.low; above: yesterdayRow; below: calendarRow }
        Entry { id: calendarRow; icon.name: "calendar"; text: qsTr("calendar"); tip: Theme.key("calendar"); open: bar.inCalendar; above: bar.low ? todayRow : earlierRow; below: settingsRow; onClicked: bar.calendarWanted() }
        Item { width: 1; height: 7 }
        Rectangle { width: parent.width; height: 1; color: Theme.rule }
        Item { width: 1; height: 6 }
        Entry { id: settingsRow; icon.name: "gear"; text: qsTr("settings"); tip: Theme.key("settings"); open: bar.inSettings; above: calendarRow; below: settingsRow; onClicked: bar.settingsWanted() }
    }

    // What can be done with a page. Built the first time it is opened.
    Loader {
        id: menu
        active: false
        readonly property bool open: item !== null && item.visible
        function show(row: PageRow, x: real, y: real, onTrash: bool) {
            if (bar.renaming !== "")
                return
            active = true
            item.about = { id: row.boardId, pinned: row.pinned, readable: row.readable, fresh: row.fresh }
            list.currentIndex = pages.rowOf(row.boardId)
            item.popup(row, x, y)
            item.currentIndex = onTrash ? item.count - 1 : 0
        }
        sourceComponent: Menu {
            id: choices
            property var about: ({ id: "", pinned: false, readable: true, fresh: false })
            // Done once this has closed and given the keyboard back.
            property var chosen: null
            function finish() {
                const what = chosen
                chosen = null
                if (what)
                    what(about.id)
            }
            onClosed: Qt.callLater(finish)
            modal: true
            dim: false
            padding: 6
            width: 186
            enter: PopIn {}
            exit: null
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }
            component Choice: MenuItem {
                id: choice
                implicitHeight: 34
                leftPadding: 10
                opacity: enabled ? 1 : 0.4
                background: Rectangle { radius: 7; color: choice.highlighted ? Theme.selection : "transparent" }
                contentItem: Row {
                    spacing: 11
                    SketchIcon { anchors.verticalCenter: parent.verticalCenter; name: choice.icon.name; size: 19; color: choice.highlighted ? Theme.accent : Theme.faint }
                    InkText { anchors.verticalCenter: parent.verticalCenter; text: choice.text; font.pixelSize: Theme.px(17) }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
            Choice { icon.name: "pencil"; text: qsTr("rename"); enabled: choices.about.readable; onTriggered: choices.chosen = bar.rename }
            Choice { icon.name: "pin"; text: choices.about.pinned ? qsTr("unpin") : qsTr("pin"); enabled: !choices.about.fresh; onTriggered: { const to = !choices.about.pinned; choices.chosen = id => bar.pin(id, to) } }
            Choice { icon.name: "copy"; text: qsTr("duplicate"); enabled: choices.about.readable && !choices.about.fresh; onTriggered: choices.chosen = bar.duplicate }
            Choice { icon.name: "share"; text: qsTr("export"); enabled: choices.about.readable; onTriggered: choices.chosen = bar.exportWanted }
            Choice { icon.name: "trash"; text: qsTr("move to trash"); onTriggered: choices.chosen = bar.trash }
        }
    }
}
