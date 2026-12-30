import QtQuick
import QtQuick.Controls.Basic

// The whiteboard's one small toolbar.
Rectangle {
    id: bar
    required property BoardCanvas canvas
    required property BoardDocument document
    signal pictureWanted

    width: row.width + 20
    height: 48
    radius: 14
    color: Theme.card
    border.color: Theme.rule

    // Clicks on the bar itself must not draw on the board beneath.
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: wheel => wheel.accepted = true }

    component Tool: AbstractButton {
        id: tool
        property bool active: false
        property real iconSize: 22
        width: 36
        height: 36
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        focusPolicy: Qt.TabFocus
        Accessible.name: text
        opacity: enabled ? 1 : 0.35
        background: Rectangle {
            radius: 9
            color: tool.active ? Theme.selection : Qt.alpha(Theme.selection, 0)
            Behavior on color { ColorAnimation { duration: 130 } }
            border.width: tool.visualFocus ? 1 : 0
            border.color: Theme.faint
        }
        contentItem: Item {
            SketchIcon {
                anchors.centerIn: parent
                name: tool.icon.name
                size: tool.iconSize
                color: tool.active ? Theme.accent : tool.hovered ? Theme.ink : Theme.faint
            }
        }
        onClicked: bar.canvas.forceActiveFocus()
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Hint { text: tool.text }
    }
    component Gap: Item {
        width: 13
        height: 48
        Rectangle { anchors.centerIn: parent; width: 1; height: 22; color: Theme.rule }
    }

    Row {
        id: row
        anchors.centerIn: parent
        height: parent.height

        Repeater {
            model: [
                { icon: "select", tool: BoardCanvas.Select, text: qsTr("Select (V)") },
                { icon: "pen", tool: BoardCanvas.Pen, text: qsTr("Pen (P)") },
                { icon: "rect", tool: BoardCanvas.Rectangle, text: qsTr("Rectangle (R)") },
                { icon: "arrow", tool: BoardCanvas.Arrow, text: qsTr("Arrow (A)") },
                { icon: "text", tool: BoardCanvas.Text, text: qsTr("Text (T)") },
                { icon: "eraser", tool: BoardCanvas.Eraser, text: qsTr("Eraser (E)") }
            ]
            Tool {
                required property var modelData
                icon.name: modelData.icon
                text: modelData.text
                active: bar.canvas.tool === modelData.tool
                onClicked: bar.canvas.tool = modelData.tool
            }
        }
        Tool { icon.name: "picture"; text: qsTr("Add pictures (I)"); onClicked: bar.pictureWanted() }

        Gap {}

        Repeater {
            model: [qsTr("Ink"), qsTr("Red"), qsTr("Orange"), qsTr("Green"), qsTr("Blue"), qsTr("Purple")]
            Tool {
                id: swatch
                required property int index
                required property string modelData
                width: 26
                text: modelData
                onClicked: bar.canvas.color = index
                background: null
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 24; height: 24; radius: 12
                        color: "transparent"
                        border.width: bar.canvas.color === swatch.index || swatch.visualFocus ? 1.6 : 0
                        border.color: Theme.boardColors[swatch.index]
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        width: swatch.hovered ? 16 : 14
                        Behavior on width { NumberAnimation { duration: 120 } }
                        height: width; radius: width / 2
                        color: Theme.boardColors[swatch.index]
                    }
                }
            }
        }

        Gap {}

        Repeater {
            model: [qsTr("Thin"), qsTr("Medium"), qsTr("Bold")]
            Tool {
                id: weight
                required property int index
                required property string modelData
                width: 30
                text: modelData
                active: bar.canvas.thickness === index
                onClicked: bar.canvas.thickness = index
                contentItem: Item {
                    Rectangle {
                        anchors.centerIn: parent
                        width: 16
                        height: [1.5, 3, 6][weight.index]
                        radius: height / 2
                        rotation: -14
                        antialiasing: true
                        color: weight.active ? Theme.accent : weight.hovered ? Theme.ink : Theme.faint
                        Behavior on color { ColorAnimation { duration: 150 } }
                    }
                }
            }
        }
        Tool { icon.name: "fill"; text: qsTr("Fill rectangles"); active: bar.canvas.filled; onClicked: bar.canvas.filled = !bar.canvas.filled }

        Gap {}

        Tool { icon.name: "undo"; text: qsTr("Undo (%1)").arg(Shortcuts.shown("Ctrl+Z")); enabled: bar.document.canUndo && bar.canvas.editable; onClicked: { bar.canvas.finish(); bar.document.undo() } }
        Tool { icon.name: "redo"; text: qsTr("Redo (%1)").arg(Shortcuts.shown("Ctrl+Shift+Z")); enabled: bar.document.canRedo && bar.canvas.editable; onClicked: { bar.canvas.finish(); bar.document.redo() } }
        Tool { icon.name: "fit"; text: qsTr("Show everything"); onClicked: bar.canvas.zoomToFit() }
    }
}
