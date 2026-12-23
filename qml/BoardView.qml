import QtQuick
import QtQuick.Controls.Basic

Item {
    id: view

    readonly property alias library: library
    readonly property alias canvas: surface.canvas

    // False if something is still unsaved.
    function flush(): bool { canvas.finish(); return library.flush() }
    // Saves, half-typed text included, without interrupting anything.
    function save() { surface.syncDraft(); library.flush() }
    function refresh() { surface.syncDraft(); library.refresh() }
    function focusCanvas() { if (visible) canvas.forceActiveFocus() }
    function newBoard() {
        canvas.finish()
        if (library.newBoard())
            canvas.tool = BoardCanvas.Pen
        focusCanvas()
    }
    function openBoard(id: string) { canvas.finish(); library.openBoard(id); focusCanvas() }
    function openLast() { library.openLast(Settings.lastBoard) }
    function showBoards(anchor: Item) { canvas.finish(); boards.active = true; boards.item.parent = anchor; boards.item.open() }

    onVisibleChanged: if (visible) focusCanvas(); else flush()

    BoardLibrary {
        id: library
        onBoardChanged: {
            Settings.lastBoard = boardId
            if (view.shownBoard !== boardId) {
                view.shownBoard = boardId
                surface.canvas.zoomToFit()
            }
        }
    }
    property string shownBoard: ""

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
        font.pixelSize: 20
    }

    PointHandler { id: pressed } // only watches; hides the hint as soon as a stroke begins
    InkText {
        anchors.centerIn: parent
        visible: library.document.empty && library.editable && !drawing && !surface.editingText
        readonly property bool drawing: pressed.active
        text: qsTr("draw something")
        color: Theme.rule
        font.pixelSize: 26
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
                    ? qsTr("Not saved: %1 Your drawing is still here.").arg(library.message)
                    : library.message
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("keep what I see here"); onClicked: { canvas.finish(); library.keepMine(); view.focusCanvas() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("use the file on disk"); onClicked: { canvas.finish(); library.useDisk(); view.focusCanvas() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.SaveFailed; text: qsTr("try again"); onClicked: { view.flush(); view.focusCanvas() } }
            }
        }
    }

    BoardTools {
        // In the middle, but clear of the gear, and smaller if the window is very narrow.
        readonly property real gearSpace: 64
        anchors { bottom: parent.bottom; bottomMargin: 16 }
        transformOrigin: Item.BottomLeft
        scale: Math.min(1, (view.width - gearSpace - 12) / width)
        x: Math.max(gearSpace, (view.width - width * scale) / 2)
        canvas: surface.canvas
        document: library.document
        visible: library.editable
    }

    // Built the first time it is opened.
    Loader {
        id: boards
        active: false
        sourceComponent: BoardsPanel {
            library: view.library
            onPicked: id => { close(); view.openBoard(id) }
            onNewWanted: { close(); view.newBoard() }
            onClosed: view.focusCanvas()
        }
    }
}
