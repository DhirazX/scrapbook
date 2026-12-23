import QtQuick
import QtQuick.Controls.Basic

// The tooltip of the button it is in, made only when first pointed at, to keep startup
// fast. Goes away once the button is clicked, until the mouse returns.
Loader {
    id: hint
    property string text
    property bool wanted: true
    property bool beside: false // to the right, where above or below would cover a list
    property bool clicked: false
    readonly property AbstractButton button: parent as AbstractButton
    readonly property bool pointedAt: button !== null && button.hovered
    active: false
    onPointedAtChanged: {
        clicked = false
        if (pointedAt)
            active = true
    }
    Connections { target: hint.button; function onClicked() { hint.clicked = true } }
    sourceComponent: ToolTip {
        parent: hint.button
        visible: hint.pointedAt && hint.wanted && !hint.clicked && hint.text !== ""
        delay: 600
        padding: 6
        horizontalPadding: 10
        x: hint.beside ? hint.button.width + 6 : (hint.button.width - width) / 2
        y: hint.beside ? (hint.button.height - height) / 2
            : hint.button.mapToItem(null, 0, 0).y < 60 ? hint.button.height + 4 : -height - 4 // below in the header
        contentItem: InkText { text: hint.text; font.pixelSize: Theme.px(15) }
        background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 7 }
    }
}
