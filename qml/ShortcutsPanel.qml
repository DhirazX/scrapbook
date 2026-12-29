import QtQuick
import QtQuick.Controls.Basic

// Every key worth knowing, on one card in the middle of the window.
Popup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(860, parent ? parent.width - 48 : 860)
    height: Math.min(implicitHeight, parent ? parent.height - 32 : 520)
    padding: 26
    modal: true
    transformOrigin: Popup.Center
    enter: PopIn {}
    dim: false
    focus: true
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }

    component KeyList: Column {
        id: group
        required property string title
        required property var rows // [keys, what they do]
        property real keyWidth: 104
        spacing: 5
        InkText { text: group.title; font.pixelSize: Theme.px(22); color: Theme.accent; bottomPadding: 6 }
        Repeater {
            model: group.rows
            Row {
                id: line
                required property var modelData
                Accessible.role: Accessible.StaticText
                Accessible.name: modelData[0] + ": " + modelData[1]
                InkText { width: group.keyWidth; text: line.modelData[0]; font.pixelSize: Theme.px(16); color: Theme.ink }
                InkText { width: group.width - group.keyWidth; text: line.modelData[1]; font.pixelSize: Theme.px(16); color: Theme.faint; wrapMode: Text.Wrap }
            }
        }
    }

    contentItem: Flickable {
        id: scroller
        implicitHeight: groups.implicitHeight
        contentHeight: groups.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        clip: interactive
        focus: true
        Keys.onDownPressed: contentY = Math.max(0, Math.min(contentHeight - height, contentY + 40))
        Keys.onUpPressed: contentY = Math.max(0, contentY - 40)
        ScrollBar.vertical: ScrollBar { policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        SmoothScroll { flick: scroller; bar: scroller.ScrollBar.vertical }

        Flow {
            id: groups
            width: scroller.width
            spacing: 24
            readonly property int across: width >= 740 ? 3 : 2
            readonly property real columnWidth: Math.floor((width - (across - 1) * spacing) / across)

            KeyList {
                width: groups.columnWidth
                title: qsTr("anywhere")
                rows: [
                    ["Ctrl+F", qsTr("search everything")],
                    ["Ctrl+N", qsTr("new page")],
                    ["Ctrl+O", qsTr("open a text file")],
                    ["Ctrl+E", qsTr("export")],
                    ["Ctrl+B", qsTr("open or close the sidebar")],
                    ["Ctrl+P", qsTr("pages in the sidebar")],
                    ["F2", qsTr("rename the page")],
                    ["Alt+Left", qsTr("the one before")],
                    ["Alt+Right", qsTr("the one after")],
                    ["Ctrl+\\", qsTr("writing, both, whiteboard")],
                    ["Ctrl+1", qsTr("pages")],
                    ["Ctrl+2", qsTr("journal")],
                    ["Ctrl+,", qsTr("settings")],
                    ["F1", qsTr("this card")]
                ]
            }
            KeyList {
                width: groups.columnWidth
                title: qsTr("writing")
                rows: [
                    ["Ctrl+T", qsTr("today's journal")],
                    ["Ctrl+D", qsTr("journal calendar")],
                    ["Tab", qsTr("indent a list")],
                    ["Ctrl+Space", qsTr("task, done, not done")],
                    ["[[", qsTr("link to a page")],
                    ["Ctrl+Enter", qsTr("open the link")],
                    ["Ctrl + / -", qsTr("larger, smaller")],
                    ["Ctrl+0", qsTr("normal size")],
                    [qsTr("drag selection"), qsTr("to the whiteboard")],
                    ["# ", qsTr("heading")],
                    ["- ", qsTr("list")],
                    ["**text**", qsTr("bold")],
                    ["*text*", qsTr("italic")]
                ]
            }
            KeyList {
                width: groups.columnWidth
                title: qsTr("drawing")
                rows: [
                    ["V, P", qsTr("select, pen")],
                    ["R, A", qsTr("rectangle, arrow")],
                    ["T, E", qsTr("text, eraser")],
                    ["I", qsTr("add pictures")],
                    ["Shift", qsTr("straight or square")],
                    ["Space+drag", qsTr("move around")],
                    ["Ctrl + / -", qsTr("zoom")],
                    ["Ctrl+0", qsTr("normal size")],
                    ["Ctrl+Z, Y", qsTr("undo, redo")],
                    ["Ctrl+D", qsTr("duplicate")],
                    ["Arrow keys", qsTr("nudge")],
                    ["Escape", qsTr("finish typing")]
                ]
            }
        }
    }
}
