import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: button
    property bool highlighted: false
    property string tip
    padding: 6
    focusPolicy: Qt.TabFocus
    font { family: Theme.family; pixelSize: 18 }
    contentItem: InkText {
        text: button.text
        font: button.font
        elide: Text.ElideRight
        color: button.highlighted || button.hovered || button.visualFocus ? Theme.accent : Theme.faint
        opacity: button.enabled ? 1 : 0.5
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    ToolTip.visible: hovered && tip !== ""
    ToolTip.text: tip
    ToolTip.delay: 600
}
