import QtQuick
import QtQuick.Controls.Basic

Item {
    id: view

    // False if something is still unsaved.
    function flush(): bool { return journal.flush() }
    function refresh() { journal.refresh() }
    readonly property alias journal: journal

    onVisibleChanged: if (visible) editor.forceActiveFocus(); else journal.flush()

    JournalController {
        id: journal
        Component.onCompleted: {
            setColors("#b5ab9c", Theme.accent)
            journal.editor = editor
        }
        onDayChanged: page.contentY = 0
    }

    Shortcut { enabled: view.visible; sequence: "Alt+Left"; onActivated: journal.step(-1) }
    Shortcut { enabled: view.visible; sequence: "Alt+Right"; onActivated: journal.step(1) }
    Shortcut { enabled: view.visible; sequence: "Ctrl+T"; onActivated: journal.openToday() }
    Shortcut { enabled: view.visible; sequence: "Ctrl+D"; onActivated: calendar.show() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Find]; onActivated: search.show() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Save]; onActivated: journal.flush() }

    Item {
        id: header
        width: Math.min(parent.width - 48, Theme.columnWidth + 48)
        height: 48
        anchors.horizontalCenter: parent.horizontalCenter

        Row {
            anchors.verticalCenter: parent.verticalCenter
            spacing: 4
            TextButton { text: "‹"; font.pixelSize: 26; tip: qsTr("Previous day (Alt+Left)"); onClicked: { journal.step(-1); editor.forceActiveFocus() } }
            TextButton {
                id: dateButton
                text: journal.title
                font.pixelSize: 24
                highlighted: true
                tip: qsTr("Calendar (Ctrl+D)")
                onClicked: calendar.show()
            }
            TextButton { text: "›"; font.pixelSize: 26; tip: qsTr("Next day (Alt+Right)"); onClicked: { journal.step(1); editor.forceActiveFocus() } }
        }
        Row {
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 8
            TextButton {
                visible: journal.day !== journal.today
                text: qsTr("today"); tip: qsTr("Ctrl+T")
                onClicked: { journal.openToday(); editor.forceActiveFocus() }
            }
            TextButton { text: qsTr("search"); tip: qsTr("Ctrl+F"); onClicked: search.show() }
        }
    }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        id: problem
        readonly property bool active: journal.message !== ""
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
                    : journal.message
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: journal.state === JournalController.Conflict; text: qsTr("keep what I see here"); onClicked: journal.keepMine() }
                TextButton { highlighted: true; visible: journal.state === JournalController.Conflict; text: qsTr("use the file on disk"); onClicked: journal.useDisk() }
                TextButton { highlighted: true; visible: journal.state === JournalController.SaveFailed; text: qsTr("try again"); onClicked: journal.flush() }
            }
        }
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
            const margin = journal.lineHeight
            if (r.y < contentY)
                contentY = r.y
            else if (r.y + r.height > contentY + height - margin)
                contentY = r.y + r.height - height + margin
        }

        TapHandler { onTapped: editor.forceActiveFocus() }

        // Ruled paper: only the visible rules exist, and they scroll with the text.
        Repeater {
            model: Math.ceil(page.height / journal.lineHeight) + 1
            Rectangle {
                required property int index
                x: editor.x - 24
                y: (Math.floor(page.contentY / journal.lineHeight) + index + 1) * journal.lineHeight
                width: editor.width + 48
                height: 1
                color: Theme.rule
            }
        }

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

            InkText {
                visible: editor.length === 0
                y: (journal.lineHeight - height) / 2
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
            y: header.height
            onPicked: (day, position, length) => {
                close()
                if (journal.open(day))
                    editor.select(position, position + length)
            }
            onClosed: editor.forceActiveFocus()
        }
    }
}
