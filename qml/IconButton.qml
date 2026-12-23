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
        color: button.highlighted || button.hovered || button.visualFocus ? Theme.accent : Theme.faint
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    ToolTip.visible: hovered && enabled && opacity > 0
    ToolTip.text: text
    ToolTip.delay: 600
}
