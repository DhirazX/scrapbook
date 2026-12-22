import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    width: 1100
    height: 760
    visible: true
    title: devBuild ? qsTr("scrapbook (dev)") : qsTr("scrapbook")
    color: Theme.paper

    required property bool devBuild
    property int section: 0
    property bool closeAnyway: false

    onActiveChanged: if (active) journal.refresh(); else journal.flush()
    onClosing: close => {
        if (!closeAnyway && !journal.flush()) {
            close.accepted = false
            section = 0
            unsavedLoader.active = true
            unsavedLoader.item.open()
        }
    }

    Loader {
        id: unsavedLoader
        active: false
        sourceComponent: Popup {
            parent: window.contentItem
            anchors.centerIn: parent
            modal: true
            focus: true
            padding: 24
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }
            contentItem: Column {
                spacing: 14
                InkText {
                    text: qsTr("This entry could not be saved.\nClosing now loses the unsaved changes.")
                    color: Theme.ink
                    font.pixelSize: 20
                }
                Row {
                    spacing: 20
                    TextButton { highlighted: true; text: qsTr("go back"); onClicked: unsavedLoader.item.close() }
                    TextButton { text: qsTr("close without saving"); onClicked: { window.closeAnyway = true; window.close() } }
                }
            }
        }
    }

    Shortcut { sequence: "Ctrl+1"; onActivated: window.section = 0 }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.section = 1 }

    component SectionLabel: InkText {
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
            id: journal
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
