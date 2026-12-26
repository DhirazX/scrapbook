import QtQuick
import QtQuick.Controls.Basic

AbstractButton {
    id: button
    property bool highlighted: false
    property string tip
    padding: 6
    focusPolicy: Qt.TabFocus
    font { family: Theme.family; pixelSize: Theme.px(18) }
    contentItem: InkText {
        text: button.text
        font: button.font
        elide: Text.ElideRight
        color: button.highlighted || button.hovered || button.visualFocus ? Theme.accent : Theme.faint
        Behavior on color { ColorAnimation { duration: 150 } }
        opacity: button.enabled ? 1 : 0.5
    }
    HoverHandler { cursorShape: Qt.PointingHandCursor }
    Hint { text: button.tip }
}
