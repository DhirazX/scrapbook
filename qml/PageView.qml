import QtQuick
import QtQuick.Controls.Basic

// A page: notes and a whiteboard side by side, or above each other in a narrow window.
Item {
    id: view

    readonly property alias library: library
    readonly property alias canvas: surface.canvas
    signal edited() // something was typed in the notes

    // False if something is still unsaved.
    function flush(): bool { canvas.finish(); return library.flush() }
    // Saves, half-typed text included, without interrupting anything.
    function save() { surface.syncDraft(); library.flush() }
    function refresh() { surface.syncDraft(); library.refresh() }
    function focusNotes() { if (visible) notes.editor.forceActiveFocus() }
    // Back to whichever side was in use, after a popup.
    property bool drawingLast: false
    function refocus() { if (!visible) return; if (drawingLast) canvas.forceActiveFocus(); else notes.editor.forceActiveFocus() }
    Connections { target: notes.editor; function onActiveFocusChanged() { if (notes.editor.activeFocus) view.drawingLast = false } }
    Connections { target: surface.canvas; function onActiveFocusChanged() { if (surface.canvas.activeFocus) view.drawingLast = true } }
    function newPage() {
        canvas.finish()
        if (library.newBoard())
            canvas.tool = BoardCanvas.Pen
        focusNotes()
    }
    function openPage(id: string) { canvas.finish(); library.openBoard(id); focusNotes() }
    function show(id: string, position: int, length: int) {
        openPage(id)
        if (position >= 0 && library.boardId === id)
            notes.select(position, length)
    }
    function step(direction: int) { canvas.finish(); library.step(direction); focusNotes() }
    function openLast() { library.openLast(Settings.lastBoard) }
    function closePopups() { if (pages.item) pages.item.close() }
    function showPages(anchor: Item) { canvas.finish(); pages.active = true; pages.item.parent = anchor; pages.item.open() }

    onVisibleChanged: if (visible) refocus(); else flush()

    Shortcut { enabled: view.visible; sequence: "Alt+Left"; onActivated: view.step(-1) }
    Shortcut { enabled: view.visible; sequence: "Alt+Right"; onActivated: view.step(1) }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Save]; onActivated: view.save() }

    BoardLibrary {
        id: library
        onBoardChanged: {
            Settings.lastBoard = boardId
            if (view.shownPage !== boardId) {
                if (view.shownPage !== "")
                    notes.turnPage()
                view.shownPage = boardId
                settling.restart()
                Qt.callLater(surface.canvas.zoomToFit)
            }
        }
    }
    property string shownPage: ""
    // A tiling desktop resizes a new window just after it appears; the drawing should still fit.
    Timer { id: settling; interval: 1500 }
    function resized() { if (settling.running && !pressed.active) Qt.callLater(surface.canvas.zoomToFit) }

    readonly property bool stacked: width < 760
    readonly property real along: stacked ? height : width
    readonly property real cut: Math.round(Math.max(stacked ? 120 : 220, Math.min(along - (stacked ? 160 : 260), along * (dragged >= 0 ? dragged : Settings.notesShare))))
    property real dragged: -1 // where the divider is while it is being dragged

    WritingArea {
        id: notes
        width: view.stacked ? view.width : view.cut
        height: view.stacked ? view.cut : view.height
        clip: true
        markdown: library.notes
        placeholder: qsTr("Think out loud…")
        sideMargin: 32
        onTyped: view.edited()
        Component.onCompleted: library.notes.item = editor
    }

    Item {
        id: drawing
        x: view.stacked ? 0 : view.cut + 1
        y: view.stacked ? view.cut + 1 : 0
        width: view.width - x
        height: view.height - y
        clip: true
        onWidthChanged: view.resized()
        onHeightChanged: view.resized()

        BoardCanvasView {
            id: surface
            anchors.fill: parent
            canvas.document: library.document
            canvas.editable: library.editable
            canvas.palette: Theme.boardColors
            canvas.accent: Theme.accent
            canvas.fontFamily: Theme.family
        }

        // Shapes are drawn by the graphics card; Qt's software fallback would show nothing.
        InkText {
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 90 }
            visible: GraphicsInfo.api === GraphicsInfo.Software
            text: qsTr("Drawings can't be shown without graphics acceleration.\nThey are still saved.")
            horizontalAlignment: Text.AlignHCenter
            color: Theme.faint
            font.pixelSize: 16
        }

        PointHandler { id: pressed } // only watches; hides the hint as soon as a stroke begins
        InkText {
            anchors.centerIn: parent
            visible: library.document.empty && library.editable && !pressed.active && !surface.editingText
            text: qsTr("draw something")
            color: Theme.rule
            font.pixelSize: 26
        }

        BoardTools {
            // Smaller when there is little room; clear of the gear when that is below the notes.
            readonly property real start: view.stacked ? 64 : 12
            anchors { bottom: parent.bottom; bottomMargin: 16 }
            transformOrigin: Item.BottomLeft
            scale: Math.min(1, (parent.width - start - 12) / width)
            x: Math.max(start, (parent.width - width * scale) / 2)
            canvas: surface.canvas
            document: library.document
            visible: library.editable
        }
    }

    // Between them, to drag; a double click puts it back.
    Item {
        id: divider
        x: view.stacked ? 0 : view.cut - 5
        y: view.stacked ? view.cut - 5 : 0
        width: view.stacked ? view.width : 11
        height: view.stacked ? 11 : view.height
        Rectangle {
            anchors.centerIn: parent
            width: view.stacked ? parent.width : grip.containsMouse || grip.pressed ? 3 : 1
            height: view.stacked ? (grip.containsMouse || grip.pressed ? 3 : 1) : parent.height
            color: grip.containsMouse || grip.pressed ? Theme.accent : Theme.rule
        }
        MouseArea {
            id: grip
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: view.stacked ? Qt.SplitVCursor : Qt.SplitHCursor
            onPositionChanged: mouse => {
                if (!pressed)
                    return
                const at = mapToItem(view, mouse.x, mouse.y)
                view.dragged = Math.max(0, (view.stacked ? at.y : at.x) / view.along)
            }
            onReleased: { if (view.dragged >= 0) Settings.notesShare = view.dragged; view.dragged = -1 }
            onCanceled: view.dragged = -1
            onDoubleClicked: Settings.notesShare = 0.4
        }
    }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        anchors { top: parent.top; topMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, 640)
        height: problemColumn.implicitHeight + 20
        visible: library.message !== ""
        color: Theme.selection
        radius: 8
        Column {
            id: problemColumn
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 14 }
            InkText {
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: 17
                text: library.state === BoardLibrary.SaveFailed
                    ? qsTr("Not saved: %1 Your page is still here.").arg(library.message)
                    : library.message
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("keep what I see here"); onClicked: { surface.canvas.finish(); library.keepMine(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("use the file on disk"); onClicked: { surface.canvas.finish(); library.useDisk(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.SaveFailed; text: qsTr("try again"); onClicked: { view.flush(); view.focusNotes() } }
            }
        }
    }

    // Built the first time it is opened.
    Loader {
        id: pages
        active: false
        sourceComponent: PagesPanel {
            library: view.library
            onPicked: id => { close(); view.openPage(id) }
            onNewWanted: { close(); view.newPage() }
            onClosed: view.refocus()
        }
    }
}
