import QtQuick
import QtQuick.Controls.Basic

// The list of pages, under the page's name in the header.
Popup {
    id: panel
    required property BoardLibrary library
    signal picked(string id)
    signal newWanted()

    property string renaming: ""
    property string problem: ""
    onRenamingChanged: library.holdList = renaming !== ""
    onClosed: renaming = ""
    property real lastTrash: 0
    function trash(id: string) {
        // The next row slides under the pointer; a double click must not take it too.
        if (Date.now() - lastTrash < 700)
            return
        lastTrash = Date.now()
        problem = library.trash(id)
    }

    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? parent.height + 8 : 0
    margins: 12
    width: 420
    padding: 12
    transformOrigin: Popup.Top
    enter: PopIn {}
    focus: true
    onAboutToShow: { problem = ""; renaming = ""; library.refresh() }
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }

    contentItem: Column {
        spacing: 4

        TextButton {
            text: qsTr("+ new page")
            highlighted: true
            tip: qsTr("Ctrl+N")
            onClicked: panel.newWanted()
        }

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, 440)
            clip: true
            model: panel.library
            boundsBehavior: Flickable.StopAtBounds
            section.property: "group"
            section.delegate: InkText {
                required property string section
                text: section
                leftPadding: 10
                topPadding: 8
                bottomPadding: 2
                color: Theme.faint
                font.pixelSize: 15
            }
            ScrollBar.vertical: ScrollBar {}

            delegate: Item {
                id: row
                required property string boardId
                required property string name
                required property string when
                required property string beginning
                required property bool readable
                required property bool current
                readonly property bool editing: panel.renaming === boardId
                width: ListView.view.width
                height: beginning !== "" ? 54 : 42

                HoverHandler { id: over }
                Rectangle {
                    anchors.fill: parent
                    radius: 8
                    color: over.hovered || openButton.visualFocus ? Theme.paper : "transparent"
                }
                AbstractButton {
                    id: openButton
                    anchors { fill: parent; rightMargin: 76 }
                    visible: !row.editing
                    leftPadding: 10
                    Accessible.name: row.name
                    onClicked: panel.picked(row.boardId)
                    contentItem: Column {
                        topPadding: Math.max(0, (openButton.height - title.height - (hint.visible ? hint.height : 0)) / 2 - openButton.topPadding)
                        InkText {
                            id: title
                            width: parent.width
                            text: row.name
                            elide: Text.ElideRight
                            font.pixelSize: 18
                            color: !row.readable ? Theme.faint : row.current ? Theme.accent : Theme.ink
                        }
                        InkText {
                            id: hint
                            width: parent.width
                            visible: row.beginning !== ""
                            text: row.beginning
                            elide: Text.ElideRight
                            font.pixelSize: 15
                            color: Theme.faint
                        }
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
                InkText {
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    visible: !over.hovered && !row.editing
                    text: row.when
                    color: Theme.faint
                    font.pixelSize: 15
                }
                Row {
                    anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    visible: over.hovered && !row.editing
                    IconButton { visible: row.readable; icon.name: "pencil"; iconSize: 20; text: qsTr("Rename"); onClicked: panel.renaming = row.boardId }
                    IconButton { icon.name: "trash"; iconSize: 20; text: qsTr("Move to trash"); onClicked: panel.trash(row.boardId) }
                }
                TextField {
                    id: field
                    anchors { fill: parent; margins: 3 }
                    visible: row.editing
                    onVisibleChanged: if (visible) { text = row.name; selectAll(); forceActiveFocus() }
                    font { family: Theme.family; pixelSize: 18 }
                    color: Theme.ink
                    selectionColor: Theme.selection
                    selectedTextColor: Theme.ink
                    maximumLength: 120
                    background: Rectangle { radius: 6; color: Theme.paper; border.color: Theme.accent }
                    function done() {
                        if (!row.editing)
                            return
                        const wanted = text.trim()
                        list.forceActiveFocus() // or the hidden field keeps eating Escape
                        panel.renaming = ""
                        if (wanted !== "" && wanted !== row.name)
                            panel.problem = panel.library.rename(row.boardId, wanted)
                    }
                    onAccepted: done()
                    onActiveFocusChanged: if (!activeFocus) done()
                    Keys.onEscapePressed: { panel.renaming = ""; list.forceActiveFocus() }
                }
            }
        }

        InkText {
            width: parent.width
            visible: text !== ""
            text: panel.problem !== "" ? panel.problem : list.count === 0 ? qsTr("Pages you write or draw on show up here.") : ""
            wrapMode: Text.Wrap
            leftPadding: 6
            font.pixelSize: 16
            color: Theme.faint
        }
    }
}
