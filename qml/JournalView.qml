import QtQuick
import QtQuick.Controls.Basic

Item {
    id: view

    // False if something is still unsaved.
    function flush(): bool { return journal.flush() }
    function refresh() { journal.refresh() }
    function focusEditor() { if (visible) editor.forceActiveFocus() }

    // How visible everything but the page is, 0 to 1.
    property real chrome: 1
    // Space the header leaves on its right for the window's own buttons.
    property real headerInset: 0
    // The user changed the text.
    signal edited()

    onVisibleChanged: if (visible) editor.forceActiveFocus(); else journal.flush()

    JournalController {
        id: journal
        lineHeight: Theme.lineHeight
        textSize: Theme.textSize
        // Read through properties, so a theme change recolours the entry.
        property color markerColor: Theme.marker
        property color accentColor: Theme.accent
        onMarkerColorChanged: setColors(markerColor, accentColor)
        onAccentColorChanged: setColors(markerColor, accentColor)

        property string lastShown: ""
        Component.onCompleted: {
            setColors(markerColor, accentColor)
            journal.editor = editor
        }
        onEntryShown: {
            if (lastShown !== "" && lastShown !== day) {
                // Today opens where writing left off; other days open at the top.
                if (day !== today)
                    page.contentY = 0
                turnPage.restart()
            }
            lastShown = day
        }
    }

    NumberAnimation { id: turnPage; target: editor; property: "opacity"; from: 0; to: 1; duration: 140; easing.type: Easing.OutQuad }

    Shortcut { enabled: view.visible; sequence: "Alt+Left"; onActivated: journal.step(-1) }
    Shortcut { enabled: view.visible; sequence: "Alt+Right"; onActivated: journal.step(1) }
    Shortcut { enabled: view.visible; sequence: "Ctrl+T"; onActivated: journal.openToday() }
    Shortcut { enabled: view.visible; sequence: "Ctrl+D"; onActivated: calendar.show() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Find]; onActivated: search.show() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Save]; onActivated: journal.flush() }

    Item {
        id: header
        width: Math.min(parent.width - 48, Theme.columnWidth + 48)
        height: 40
        y: 14
        anchors.horizontalCenter: parent.horizontalCenter
        opacity: view.chrome

        Row {
            anchors.verticalCenter: parent.verticalCenter
            x: -6
            spacing: 2
            IconButton { anchors.verticalCenter: parent.verticalCenter; icon.name: "left"; iconSize: 20; text: qsTr("Previous day (Alt+Left)"); onClicked: { journal.step(-1); editor.forceActiveFocus() } }
            TextButton {
                anchors.verticalCenter: parent.verticalCenter
                text: journal.title
                font.pixelSize: 22
                highlighted: true
                tip: qsTr("Calendar (Ctrl+D)")
                onClicked: calendar.show()
            }
            IconButton { anchors.verticalCenter: parent.verticalCenter; icon.name: "right"; iconSize: 20; text: qsTr("Next day (Alt+Right)"); onClicked: { journal.step(1); editor.forceActiveFocus() } }
            TextButton {
                anchors.verticalCenter: parent.verticalCenter
                visible: journal.day !== journal.today
                text: qsTr("today"); tip: qsTr("Ctrl+T")
                onClicked: { journal.openToday(); editor.forceActiveFocus() }
            }
        }
        IconButton {
            anchors { right: parent.right; rightMargin: view.headerInset; verticalCenter: parent.verticalCenter }
            icon.name: "search"
            iconSize: 22
            text: qsTr("Search (Ctrl+F)")
            onClicked: search.show()
        }
    }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        id: problem
        property bool noticeSeen: false
        readonly property bool notice: journal.message === "" && Settings.notice !== "" && !noticeSeen
        readonly property bool active: journal.message !== "" || notice
        anchors { top: header.bottom; horizontalCenter: parent.horizontalCenter }
        width: header.width
        height: active ? problemColumn.implicitHeight + 20 : 0
        visible: active
        color: Theme.selection
        radius: 8
        Column {
            id: problemColumn
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 14 }
            InkText {
                width: parent.width
                wrapMode: Text.Wrap
                color: Theme.ink
                font.pixelSize: 17
                text: journal.state === JournalController.SaveFailed
                    ? qsTr("Not saved: %1 Your text is still here.").arg(journal.message)
                    : problem.notice ? Settings.notice : journal.message
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: journal.state === JournalController.Conflict; text: qsTr("keep what I see here"); onClicked: journal.keepMine() }
                TextButton { highlighted: true; visible: journal.state === JournalController.Conflict; text: qsTr("use the file on disk"); onClicked: journal.useDisk() }
                TextButton { highlighted: true; visible: problem.notice; text: qsTr("okay"); onClicked: { problem.noticeSeen = true; editor.forceActiveFocus() } }
                TextButton { highlighted: true; visible: journal.state === JournalController.SaveFailed; text: qsTr("try again"); onClicked: journal.flush() }
            }
        }
    }

    Paper {
        anchors.fill: page
        style: Settings.paperStyle
        lineHeight: Theme.lineHeight
        contentY: page.contentY
        columnX: editor.x
        columnWidth: editor.width
    }

    Flickable {
        id: page
        anchors { top: problem.active ? problem.bottom : header.bottom; topMargin: 8; left: parent.left; right: parent.right; bottom: parent.bottom }
        contentWidth: width
        contentHeight: Math.max(height, editor.height + height / 3)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}

        function reveal(r) {
            const margin = Theme.lineHeight
            if (r.y < contentY)
                contentY = r.y
            else if (r.y + r.height > contentY + height - margin)
                contentY = r.y + r.height - height + margin
        }

        TapHandler { onTapped: editor.forceActiveFocus() }

        TextEdit {
            id: editor
            width: Math.min(page.width - 96, Theme.columnWidth)
            height: Math.max(implicitHeight, page.height)
            anchors.horizontalCenter: parent.horizontalCenter
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Theme.ink
            font { family: Theme.family; pixelSize: Theme.textSize }
            selectByMouse: true
            persistentSelection: true
            selectionColor: Theme.selection
            selectedTextColor: color
            focus: true
            onCursorRectangleChanged: page.reveal(cursorRectangle)
            onActiveFocusChanged: if (!activeFocus) journal.flush()
            Keys.onPressed: event => {
                event.accepted = false
                if (event.text !== "" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier)))
                    view.edited()
            }

            cursorDelegate: Rectangle {
                id: caret
                width: 2
                radius: 1
                color: Theme.accent
                visible: editor.activeFocus && !editor.readOnly && lit
                property bool lit: true
                Timer {
                    id: blink
                    interval: 550
                    repeat: true
                    running: editor.activeFocus
                    onTriggered: caret.lit = !caret.lit
                }
                Connections {
                    target: editor
                    function onCursorRectangleChanged() { caret.lit = true; if (blink.running) blink.restart() }
                }
            }

            InkText {
                visible: editor.length === 0
                y: Theme.lineHeight - height
                text: qsTr("Dear diary…")
                color: Theme.faint
                font.pixelSize: Theme.textSize
            }
        }
    }

    // Built the first time they are opened, to keep startup fast.
    component Panel: Loader {
        active: false
        function show() { active = true; item.open() }
    }
    Panel {
        id: calendar
        sourceComponent: CalendarPanel {
            parent: header
            x: 0
            y: header.height
            day: journal.day
            today: journal.today
            marked: journal.daysWithEntries
            onPicked: day => { close(); journal.open(day) }
            onClosed: editor.forceActiveFocus()
        }
    }
    Panel {
        id: search
        sourceComponent: SearchPanel {
            parent: view
            x: (view.width - width) / 2
            y: header.y + header.height + 6
            onPicked: (day, position, length) => {
                close()
                if (journal.open(day))
                    editor.select(position, position + length)
            }
            onClosed: editor.forceActiveFocus()
        }
    }
}
