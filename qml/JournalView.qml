import QtQuick
import QtQuick.Controls.Basic

Item {
    id: view

    // False if something is still unsaved.
    function flush(): bool { return journal.flush() }
    function refresh() { journal.refresh() }
    readonly property alias controller: journal
    function focusEditor() { if (visible) writing.editor.forceActiveFocus() }
    function show(day: string, position: int, length: int) {
        if (journal.open(day) && position >= 0)
            writing.select(position, length)
    }

    // The user changed the text.
    signal edited()

    onVisibleChanged: {
        if (visible) {
            texture.active = true
            writing.editor.forceActiveFocus()
        } else {
            journal.flush()
        }
    }

    // Loaded the first time the journal is shown, as the app usually opens on pages.
    Loader {
        id: texture
        anchors.fill: parent
        active: false
        sourceComponent: PaperTexture { contentY: writing.contentY }
    }

    JournalController {
        id: journal
        property string lastShown: ""
        Component.onCompleted: journal.editor = writing.editor
        onEntryShown: {
            if (lastShown !== "" && lastShown !== day) {
                // Today opens where writing left off; other days open at the top.
                if (day !== today)
                    writing.scrollToTop()
                writing.turnPage()
            }
            lastShown = day
        }
    }

    Shortcut { enabled: view.visible; sequence: "Alt+Left"; onActivated: journal.step(-1) }
    Shortcut { enabled: view.visible; sequence: "Alt+Right"; onActivated: journal.step(1) }
    Shortcut { enabled: view.visible; sequence: "Ctrl+T"; onActivated: journal.openToday() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Save]; onActivated: journal.flush() }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        id: problem
        property bool noticeSeen: false
        readonly property bool notice: journal.message === "" && Settings.notice !== "" && !noticeSeen
        readonly property bool active: journal.message !== "" || notice
        anchors { top: parent.top; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, Theme.columnWidth + 48)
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
                TextButton { highlighted: true; visible: problem.notice; text: qsTr("okay"); onClicked: { problem.noticeSeen = true; writing.editor.forceActiveFocus() } }
                TextButton { highlighted: true; visible: journal.state === JournalController.SaveFailed; text: qsTr("try again"); onClicked: journal.flush() }
            }
        }
    }

    WritingArea {
        id: writing
        anchors { top: problem.active ? problem.bottom : parent.top; left: parent.left; right: parent.right; bottom: parent.bottom }
        markdown: journal.markdown
        placeholder: qsTr("Dear diary…")
        onTyped: view.edited()
        Connections {
            target: writing.editor
            function onActiveFocusChanged() { if (!writing.editor.activeFocus) journal.flush() }
        }
    }
}
