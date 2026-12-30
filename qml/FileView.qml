import QtQuick
import QtQuick.Controls.Basic

// A text file from somewhere on the computer, edited where it is. It has no whiteboard:
// reaching for that offers to make a page from it instead.
Item {
    id: view

    readonly property alias controller: file
    signal pageWanted(int sides) // a Settings.Sides, for the page that would be made
    signal closeWanted()

    function flush(): bool { return file.flush() }
    function writtenText(): string { return writing.editor.text }
    function focusEditor() { if (visible && enabled) writing.editor.forceActiveFocus() }

    onVisibleChanged: if (visible) { file.refresh(); focusEditor() } else file.flush()

    FileController {
        id: file
        editor: writing.editor
        onShown: { writing.arrive(file.path, false); writing.turnPage(); strip.drop() }
    }

    Shortcut { enabled: view.enabled; sequences: [StandardKey.Save]; onActivated: file.flush() }
    Shortcut { enabled: view.enabled; sequences: Theme.keys.close_file; onActivated: view.closeWanted() }
    Shortcut { enabled: view.enabled; sequences: Theme.keys.layout; onActivated: view.pageWanted(Settings.Both) }

    // Problems stay visible until they are dealt with.
    Rectangle {
        id: problem
        readonly property bool active: file.message !== ""
        anchors { top: parent.top; topMargin: active ? 8 : 0; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, 640)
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
                textFormat: Text.PlainText
                font.pixelSize: Theme.px(17)
                text: file.state === FileController.SaveFailed ? qsTr("Not saved: %1 Your text is still here.").arg(file.message) : file.message
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: file.state === FileController.Conflict; text: qsTr("keep what I see here"); onClicked: { file.keepMine(); view.focusEditor() } }
                TextButton { highlighted: true; visible: file.state === FileController.Conflict; text: qsTr("use the file on disk"); onClicked: { file.useDisk(); view.focusEditor() } }
                TextButton { highlighted: true; visible: file.state === FileController.SaveFailed; text: qsTr("try again"); onClicked: { file.flush(); view.focusEditor() } }
                TextButton { highlighted: true; visible: file.state === FileController.SaveFailed || file.state === FileController.Locked; text: qsTr("make it a page"); onClicked: view.pageWanted(Settings.WritingOnly) }
                TextButton { highlighted: true; visible: file.state === FileController.Unreadable; text: qsTr("close it"); onClicked: view.closeWanted() }
            }
        }
    }

    WritingArea {
        id: writing
        anchors { top: problem.active ? problem.bottom : parent.top; left: parent.left; right: parent.right; bottom: parent.bottom }
        markdown: file.markdown
        plain: file.plain
        placeholder: file.path === "" || file.state === FileController.Unreadable ? "" : qsTr("an empty file")
        sideMargin: 52
        onTyped: strip.tuck()
    }

    PointHandler { parent: writing.editor; onActiveChanged: if (active) strip.tuck() }
    SidesSwitch {
        id: strip
        anchors { top: parent.top; right: parent.right; rightMargin: 12 }
        visible: !problem.active
        shown: Settings.WritingOnly
        onPicked: sides => { if (sides !== Settings.WritingOnly) view.pageWanted(sides) }
    }
}
