import QtQuick
import QtQuick.Controls.Basic

Item {
    onVisibleChanged: if (visible) editor.forceActiveFocus()

    ScrollView {
        anchors { top: parent.top; bottom: notice.top; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, Theme.columnWidth)

        TextArea {
            id: editor
            focus: true
            wrapMode: TextEdit.Wrap
            color: Theme.ink
            font.pixelSize: 22
            background: null
            placeholderText: qsTr("Dear diary…")
            placeholderTextColor: Theme.faint
            Component.onCompleted: forceActiveFocus()
        }
    }

    Text {
        id: notice
        anchors { bottom: parent.bottom; horizontalCenter: parent.horizontalCenter; bottomMargin: 12 }
        text: qsTr("Phase 0: nothing typed here is saved yet")
        color: Theme.accent
        font.pixelSize: 16
    }
}
