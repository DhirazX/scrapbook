import QtQuick
import QtQuick.Controls.Basic

// A hand-drawn icon; `text` is its tooltip and spoken name.
AbstractButton {
    id: button
    property real iconSize: 24
    property bool highlighted: false
    padding: 6
    focusPolicy: Qt.TabFocus
    Accessible.name: text
    contentItem: SketchIcon {
        name: button.icon.name
        size: button.iconSize
        scale: button.pressed ? 0.86 : 1
        Behavior on scale { NumberAnimation { duration: 110; easing.type: Easing.OutQuad } }
        color: button.highlighted || button.hovered || button.visualFocus ? Theme.accent : Theme.faint
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    Hint { text: button.text; wanted: button.enabled && button.opacity > 0 }
}
