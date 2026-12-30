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
            model: group.rows.filter(row => row[0] !== "") // a key may be turned off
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
                    [Theme.key("search"), qsTr("search everything")],
                    [Theme.key("new_page"), qsTr("new page")],
                    [Theme.key("open_file"), qsTr("open a text file")],
                    [Theme.key("export"), qsTr("export")],
                    [Theme.key("sidebar"), qsTr("open or close the sidebar")],
                    [Theme.key("find_page"), qsTr("pages in the sidebar")],
                    [Theme.key("rename"), qsTr("rename the page")],
                    [Theme.key("previous"), qsTr("the one before")],
                    [Theme.key("next"), qsTr("the one after")],
                    [Theme.key("layout"), qsTr("writing, both, whiteboard")],
                    [Theme.key("pages"), qsTr("pages")],
                    [Theme.key("journal"), qsTr("journal")],
                    [Theme.key("settings"), qsTr("settings")],
                    [Theme.key("shortcuts"), qsTr("this card")]
                ]
            }
            KeyList {
                width: groups.columnWidth
                title: qsTr("writing")
                rows: [
                    [Theme.key("today"), qsTr("today's journal")],
                    [Theme.key("journal_calendar"), qsTr("journal calendar")],
                    ["Tab", qsTr("indent a list")],
                    [Shortcuts.mac ? "Cmd+L" : "Ctrl+Space", qsTr("task, done, not done")],
                    ["[[", qsTr("link to a page")],
                    [Shortcuts.shown("Ctrl+Enter"), qsTr("open the link")],
                    [Shortcuts.shown("Ctrl + / -"), qsTr("larger, smaller")],
                    [Shortcuts.shown("Ctrl+0"), qsTr("normal size")],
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
                    [Shortcuts.shown("Ctrl + / -"), qsTr("zoom")],
                    [Shortcuts.shown("Ctrl+0"), qsTr("normal size")],
                    [Shortcuts.shown("Ctrl+Z, Y"), qsTr("undo, redo")],
                    [Shortcuts.shown("Ctrl+D"), qsTr("duplicate")],
                    ["Arrow keys", qsTr("nudge")],
                    ["Escape", qsTr("finish typing")]
                ]
            }
        }
    }
}
