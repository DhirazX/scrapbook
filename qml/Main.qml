import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    width: 1100
    height: 760
    visible: true
    title: qsTr("scrapbook")
    color: Theme.paper

    property int section: 0

    Shortcut { sequence: "Ctrl+1"; onActivated: window.section = 0 }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.section = 1 }

    component SectionLabel: Text {
        required property int index
        color: window.section === index ? Theme.accent : Theme.faint
        font.pixelSize: 20
        TapHandler { onTapped: window.section = parent.index }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
    }

    Row {
        id: tabs
        anchors { top: parent.top; horizontalCenter: parent.horizontalCenter; topMargin: 18 }
        spacing: 28
        SectionLabel { index: 0; text: qsTr("journal") }
        SectionLabel { index: 1; text: qsTr("boards") }
    }

    Item {
        anchors { top: tabs.bottom; left: parent.left; right: parent.right; bottom: parent.bottom; topMargin: 12 }

        JournalView {
            anchors.fill: parent
            visible: window.section === 0
        }

        // Created the first time boards are opened, then kept.
        Loader {
            anchors.fill: parent
            property bool opened: false
            active: opened
            visible: window.section === 1
            onVisibleChanged: if (visible) opened = true
            sourceComponent: BoardView {}
        }
    }
}
