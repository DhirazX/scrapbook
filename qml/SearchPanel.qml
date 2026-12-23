import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: panel
    signal picked(string day, int position, int length)

    width: 560
    height: Math.min(520, parent ? parent.height - 80 : 520)
    padding: 16
    focus: true
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }

    onClosed: field.openFirst = false
    onOpened: {
        field.forceActiveFocus()
        field.selectAll()
        results.refresh()
    }

    SearchModel { id: results; query: field.text
        // Entries may have changed since the panel was last open.
        function refresh() { const q = field.text; query = ""; query = Qt.binding(() => field.text) }
    }

    contentItem: Item {
        TextField {
            id: field
            width: parent.width
            placeholderText: qsTr("Search your journal")
            placeholderTextColor: Theme.faint
            color: Theme.ink
            selectionColor: Theme.selection
            selectedTextColor: Theme.ink
            font { family: Theme.family; pixelSize: 20 }
            background: Rectangle {
                color: "transparent"
                Rectangle { width: parent.width; height: 1; anchors.bottom: parent.bottom; color: Theme.accent }
            }
            Keys.onDownPressed: list.incrementCurrentIndex()
            Keys.onUpPressed: list.decrementCurrentIndex()
            // Return pressed before the results are in opens the first one when they arrive.
            property bool openFirst: false
            onTextEdited: openFirst = false
            onAccepted: if (results.busy) openFirst = true; else list.openCurrent()
        }

        ListView {
            id: list
            anchors { top: field.bottom; topMargin: 10; bottom: parent.bottom; left: parent.left; right: parent.right }
            clip: true
            model: results
            Connections {
                target: results
                function onBusyChanged() {
                    if (results.busy)
                        return;
                    list.currentIndex = results.count > 0 ? 0 : -1
                    if (field.openFirst)
                        Qt.callLater(list.openFirst) // once the list has made its rows
                }
            }
            function openFirst() {
                if (!field.openFirst)
                    return // typed on or closed in the meantime
                field.openFirst = false
                forceLayout()
                openCurrent()
            }
            function openCurrent() { if (currentItem) currentItem.clicked() }
            ScrollBar.vertical: ScrollBar {}
            delegate: ItemDelegate {
                id: row
                required property int index
                required property string day
                required property string title
                required property string snippet
                required property int position
                required property int matchLength
                width: ListView.view.width
                padding: 8
                onClicked: panel.picked(day, position, matchLength)
                background: Rectangle {
                    radius: 8
                    color: row.ListView.isCurrentItem || row.hovered ? Theme.paper : "transparent"
                }
                contentItem: Column {
                    InkText { text: row.title; color: Theme.accent; font.pixelSize: 16 }
                    InkText {
                        width: parent.width
                        text: row.snippet
                        textFormat: Text.StyledText
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        color: Theme.ink
                        font.pixelSize: 18
                    }
                }
            }
        }

        InkText {
            anchors.centerIn: list
            visible: field.text.trim() !== "" && !results.busy && results.count === 0
            text: qsTr("Nothing found")
            color: Theme.faint
            font.pixelSize: 18
        }
    }
}
