import QtQuick
import Qt.labs.platform as Native
import Scrapbook

// The menu bar at the top of a Mac's screen. In a folder of its own, as only the Mac version has it.
// It shows no keys: they would be taken twice, here and by the window. Quit comes from Qt, and
// closes the window first, which saves everything.
Native.MenuBar {
    id: bar
    required property var app // the window
    window: app

    component Choice: Native.MenuItem { role: Native.MenuItem.NoRole } // or Qt guesses one from the words
    component Edit: Choice {
        required property string keys
        onTriggered: Shortcuts.press(bar.app, keys)
    }

    Native.Menu {
        title: qsTr("File")
        // These two move to the menu with the app's name.
        Native.MenuItem { role: Native.MenuItem.AboutRole; text: qsTr("About scrapbook"); onTriggered: about.open() }
        Native.MenuItem { role: Native.MenuItem.PreferencesRole; text: qsTr("Settings…"); onTriggered: bar.app.openSettings() }
        Choice { text: qsTr("New Page"); onTriggered: bar.app.run("board") }
        Choice { text: qsTr("Today's Journal"); onTriggered: bar.app.run("journal") }
        Choice { text: qsTr("Open a Text File…"); onTriggered: bar.app.chooseFile() }
        Native.MenuSeparator {}
        Choice { text: qsTr("Export…"); enabled: bar.app.exportable; onTriggered: bar.app.openExport() }
    }
    Native.Menu {
        title: qsTr("Edit")
        Edit { text: qsTr("Undo"); keys: "Ctrl+Z" }
        Edit { text: qsTr("Redo"); keys: "Ctrl+Shift+Z" }
        Native.MenuSeparator {}
        Edit { text: qsTr("Cut"); keys: "Ctrl+X" }
        Edit { text: qsTr("Copy"); keys: "Ctrl+C" }
        Edit { text: qsTr("Paste"); keys: "Ctrl+V" }
        Edit { text: qsTr("Select All"); keys: "Ctrl+A" }
        Native.MenuSeparator {}
        Choice { text: qsTr("Search…"); onTriggered: bar.app.openSearch() }
    }
    Native.Menu {
        title: qsTr("View")
        Choice { text: bar.app.sidebarOpen ? qsTr("Close Sidebar") : qsTr("Open Sidebar"); onTriggered: if (bar.app.sidebarOpen) bar.app.closeSidebar(); else bar.app.openSidebar(false) }
        Native.MenuSeparator {}
        Choice { text: qsTr("Pages"); onTriggered: bar.app.go(Main.Pages) }
        Choice { text: qsTr("Journal"); onTriggered: bar.app.go(Main.Journal) }
        Choice { text: qsTr("Calendar"); onTriggered: bar.app.go(Main.Calendar) }
        Native.MenuSeparator {}
        Choice { text: qsTr("Minimise"); onTriggered: bar.app.showMinimized() }
    }
    Native.Menu {
        title: qsTr("Help")
        Choice { text: qsTr("Keyboard Shortcuts"); onTriggered: bar.app.showShortcuts() }
    }

    readonly property Native.MessageDialog about: Native.MessageDialog {
        title: "scrapbook"
        text: "scrapbook " + Application.version
        informativeText: qsTr("Pages for thinking, with notes and a whiteboard side by side, and a journal.") + "\n\n"
            + qsTr("Free software: GNU GPL, version 3 or later.")
        buttons: Native.MessageDialog.Ok
    }
}
