import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
    id: window
    width: 1100
    height: 760
    minimumWidth: 520
    minimumHeight: 400
    visible: true
    title: devBuild ? qsTr("scrapbook (dev)") : qsTr("scrapbook")
    color: Theme.paper

    required property bool devBuild
    property int section: 0
    property bool closeAnyway: false

    // Everything but the page fades away while writing, until the mouse moves.
    property bool writing: false
    readonly property real chrome: writing && section === 0 ? 0 : 1

    onActiveChanged: if (active) journal.refresh(); else journal.flush()
    onClosing: close => {
        if (!closeAnyway && !journal.flush()) {
            close.accepted = false
            section = 0
            unsaved.show()
        }
    }

    HoverHandler {
        property point last
        onPointChanged: {
            const p = point.position
            if (Math.abs(p.x - last.x) + Math.abs(p.y - last.y) > 3) {
                last = p
                window.writing = false
            }
        }
    }

    Shortcut { sequence: "Ctrl+1"; onActivated: window.section = 0 }
    Shortcut { sequence: "Ctrl+2"; onActivated: window.section = 1 }
    Shortcut { sequence: "Ctrl+,"; onActivated: settings.show() }

    JournalView {
        id: journal
        anchors.fill: parent
        enabled: window.section === 0 // or typing on boards would reach the hidden entry
        visible: window.section === 0
        chrome: tabs.opacity
        headerInset: tabs.width + 20
        onEdited: window.writing = true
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

    Row {
        id: tabs
        readonly property real columnRight: (window.width + Math.min(window.width - 48, Theme.columnWidth + 48)) / 2
        x: columnRight - width
        y: 14
        height: 40
        spacing: 8
        opacity: window.chrome
        Behavior on opacity { NumberAnimation { duration: 250 } }
        TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("journal"); tip: qsTr("Ctrl+1"); highlighted: window.section === 0; onClicked: window.section = 0 }
        TextButton { anchors.verticalCenter: parent.verticalCenter; text: qsTr("boards"); tip: qsTr("Ctrl+2"); highlighted: window.section === 1; onClicked: window.section = 1 }
    }

    IconButton {
        id: gear
        anchors { left: parent.left; bottom: parent.bottom; margins: 14 }
        icon.name: "gear"
        iconSize: 28
        text: qsTr("Settings (Ctrl+,)")
        opacity: window.chrome
        Behavior on opacity { NumberAnimation { duration: 250 } }
        onClicked: settings.show()
    }

    // Built the first time they are opened, to keep startup fast.
    component Panel: Loader {
        active: false
        function show() { active = true; item.open() }
    }

    Panel {
        id: settings
        sourceComponent: SettingsPanel {
            id: panel
            parent: gear
            folderExists: path => Settings.folderExists(path)

            function change(what, folder) {
                if (!journal.flush()) {
                    folderMessageIsError = true
                    folderMessage = qsTr("This entry could not be saved, so nothing was changed.")
                    return
                }
                const before = what === "journal" ? Settings.journalFolder : Settings.boardsFolder
                const problem = what === "journal" ? Settings.changeJournalFolder(folder) : Settings.changeBoardsFolder(folder)
                folderMessageIsError = problem !== ""
                folderMessage = problem !== "" ? problem
                    : Settings.usedExistingFiles() ? qsTr("That folder already had files, so you now see those. Nothing was copied; anything newer is still in %1").arg(before)
                    : qsTr("Done. The old folder was left as it was.")
            }
            onJournalFolderPicked: folder => change("journal", folder)
            onBoardsFolderPicked: folder => change("boards", folder)
            onClosed: journal.focusEditor()
        }
    }

    Panel {
        id: unsaved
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
                    font.pixelSize: 20
                }
                Row {
                    spacing: 20
                    TextButton { highlighted: true; text: qsTr("go back"); onClicked: unsaved.item.close() }
                    TextButton { text: qsTr("close without saving"); onClicked: { window.closeAnyway = true; window.close() } }
                }
            }
        }
    }
}
