import QtQuick
import QtQuick.Controls.Basic

// Writing, both or whiteboard: a small strip that hangs under the top bar. Out of the way it
// goes up behind the bar, and the tab that then sticks out brings it down again.
Item {
    id: strip

    required property int shown // a Settings.Sides
    property bool more: false // there is something on the whiteboard, which is hidden
    signal picked(int sides)

    property bool down: true
    function drop() { leaving.stop(); down = true }
    function tuck() { leaving.stop(); down = false }

    width: body.width + 8
    height: body.height + 24
    clip: true // at the edge of the bar

    Timer { id: leaving; interval: 260; onTriggered: strip.down = false } // the choice is seen first

    Item {
        id: hanging
        width: parent.width
        height: parent.height
        // The tab is fixed to the strip, so it is seen to go where it can be fetched from.
        y: strip.down ? 0 : -(body.y + body.height)
        Behavior on y { NumberAnimation { duration: 340; easing.type: Easing.InOutCubic } }

        AbstractButton {
            id: tab
            anchors { horizontalCenter: parent.horizontalCenter; top: body.bottom; topMargin: -1 }
            width: 58
            height: 17
            focusPolicy: Qt.NoFocus
            enabled: !strip.down
            opacity: strip.down ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 200 } }
            Accessible.name: qsTr("Writing, both or whiteboard")
            onClicked: strip.drop()
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            Hint { text: qsTr("writing, both or whiteboard (Ctrl+\\)"); wanted: tab.enabled }
            background: Rectangle {
                color: tab.hovered ? Theme.selection : Theme.card
                border.color: Theme.rule
                topLeftRadius: 0; topRightRadius: 0
                bottomLeftRadius: 9; bottomRightRadius: 9
            }
            contentItem: Item {
                SketchIcon { anchors.centerIn: parent; name: "right"; rotation: 90; size: 13; strokeWidth: 1.5; color: tab.hovered ? Theme.accent : Theme.faint }
                Rectangle { visible: strip.more; x: parent.width - 14; anchors.verticalCenter: parent.verticalCenter; width: 5; height: 5; radius: 2.5; color: Theme.accent }
            }
        }

        Rectangle {
            id: body
            anchors.horizontalCenter: parent.horizontalCenter
            y: 7
            width: choices.width + 6
            height: choices.height + 6
            radius: height / 2
            color: Theme.card
            border.color: Theme.rule
            MouseArea { anchors.fill: parent } // a near miss is not a stroke on the drawing

            Rectangle { // slides to what is picked
                readonly property Item at: choices.children[strip.shown === Settings.WritingOnly ? 0 : strip.shown === Settings.Both ? 1 : 2]
                x: choices.x + at.x
                y: choices.y
                width: at.width
                height: choices.height
                radius: height / 2
                color: Theme.selection
                Behavior on x { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
                Behavior on width { NumberAnimation { duration: 200; easing.type: Easing.OutCubic } }
            }
            Row {
                id: choices
                x: 3; y: 3
                component Side: AbstractButton {
                    id: side
                    required property int sides
                    leftPadding: 11; rightPadding: 11
                    topPadding: 3; bottomPadding: 3
                    focusPolicy: Qt.NoFocus
                    enabled: strip.down
                    Accessible.name: text
                    onClicked: { strip.picked(sides); leaving.restart() }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    contentItem: InkText {
                        text: side.text
                        font.pixelSize: Theme.px(15)
                        color: strip.shown === side.sides || side.hovered ? Theme.accent : Theme.faint
                    }
                }
                Side { sides: Settings.WritingOnly; text: qsTr("writing") }
                Side { sides: Settings.Both; text: qsTr("both") }
                Side { sides: Settings.DrawingOnly; text: qsTr("whiteboard") }
            }
        }
    }
}
