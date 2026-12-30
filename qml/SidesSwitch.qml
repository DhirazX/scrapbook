import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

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
    height: body.height + 42
    clip: true // at the edge of the bar

    Timer { id: leaving; interval: 260; onTriggered: strip.down = false } // the choice is seen first

    Item {
        id: hanging
        width: parent.width
        height: parent.height
        // The tab is fixed to the strip, so it is seen to go where it can be fetched from.
        y: strip.down ? 0 : -(body.y + body.height)
        Behavior on y { NumberAnimation { duration: 380; easing.type: Easing.InOutCubic } }

        AbstractButton {
            id: tab
            anchors { right: body.right; rightMargin: 14; top: body.bottom; topMargin: -1 } // under "pages" and "journal"
            width: 92
            height: 24 + 5 * near
            // Pointed at, it comes out a little further and warms up; one number moves all of it.
            property real near: hovered && enabled ? 1 : 0
            Behavior on near { NumberAnimation { duration: 240; easing.type: Easing.OutCubic } }
            scale: pressed ? 0.96 : 1
            transformOrigin: Item.Top
            Behavior on scale { NumberAnimation { duration: 120; easing.type: Easing.OutQuad } }
            focusPolicy: Qt.NoFocus
            enabled: !strip.down
            opacity: strip.down ? 0 : 1
            Behavior on opacity { NumberAnimation { duration: 200 } }
            Accessible.name: qsTr("Writing, both or whiteboard")
            onClicked: strip.drop()
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            Hint { text: Theme.withKey(qsTr("writing, both or whiteboard"), "layout"); wanted: tab.enabled }
            background: Rectangle {
                color: Qt.tint(Theme.card, Qt.alpha(Theme.accent, 0.1 * tab.near))
                border.color: Qt.tint(Theme.rule, Qt.alpha(Theme.accent, 0.45 * tab.near))
                topLeftRadius: 0; topRightRadius: 0
                bottomLeftRadius: 12; bottomRightRadius: 12
            }
            contentItem: Item {
                SketchIcon { anchors { centerIn: parent; verticalCenterOffset: 1.5 * tab.near } name: "right"; rotation: 90; size: 18; strokeWidth: 1.7; color: tab.hovered ? Theme.accent : Theme.faint }
                Rectangle { visible: strip.more; x: parent.width - 20; anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: 3; color: Theme.accent }
            }
        }

        Rectangle {
            id: body
            anchors.horizontalCenter: parent.horizontalCenter
            y: 10
            width: choices.width + 16
            height: choices.height + 10
            radius: 12 // like the tools of the drawing
            color: Theme.card
            border.color: Theme.rule
            MouseArea { anchors.fill: parent } // a near miss is not a stroke on the drawing

            Shape { // a pen stroke under what is picked; it slides along
                id: under
                readonly property Item at: choices.children[strip.shown === Settings.WritingOnly ? 0 : strip.shown === Settings.Both ? 1 : 2]
                property real long: at.width - 20
                x: choices.x + at.x + 10
                y: choices.y + choices.height - 7
                preferredRendererType: Shape.CurveRenderer
                Behavior on x { NumberAnimation { duration: 220; easing.type: Easing.InOutCubic } }
                Behavior on long { NumberAnimation { duration: 220; easing.type: Easing.InOutCubic } }
                ShapePath {
                    id: stroke
                    readonly property real w: under.long
                    strokeColor: Theme.accent
                    strokeWidth: 2.2
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    startX: 0; startY: 2.2
                    PathCubic { control1X: stroke.w * 0.3; control1Y: -0.6; control2X: stroke.w * 0.62; control2Y: 3.6; x: stroke.w; y: 0.8 }
                }
            }
            Row {
                id: choices
                x: 8; y: 4
                component Side: AbstractButton {
                    id: side
                    required property int sides
                    leftPadding: 13; rightPadding: 13
                    topPadding: 4; bottomPadding: 7
                    focusPolicy: Qt.NoFocus
                    enabled: strip.down
                    Accessible.name: text
                    onClicked: { strip.picked(sides); leaving.restart() }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    contentItem: InkText {
                        text: side.text
                        font.pixelSize: Theme.px(20)
                        color: strip.shown === side.sides ? Theme.ink : side.hovered ? Theme.accent : Theme.faint
                        Behavior on color { ColorAnimation { duration: 150 } }
                    }
                }
                Side { sides: Settings.WritingOnly; text: qsTr("writing") }
                Side { sides: Settings.Both; text: qsTr("both") }
                Side { sides: Settings.DrawingOnly; text: qsTr("whiteboard") }
            }
        }
    }
}
