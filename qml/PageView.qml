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
    // The writing, or the drawing while the writing is hidden: hidden things never get keys.
    function focusNotes() {
        if (!visible)
            return
        if (Settings.notesHidden)
            canvas.forceActiveFocus()
        else
            notes.editor.forceActiveFocus()
    }
    function toggleNotes() {
        canvas.finish()
        Settings.notesHidden = !Settings.notesHidden
        focusNotes()
    }
    // Back to whichever side was in use, after a popup.
    property bool drawingLast: false
    function refocus() { if (visible && drawingLast) canvas.forceActiveFocus(); else focusNotes() }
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
        if (position < 0 || library.boardId !== id)
            return
        Settings.notesHidden = false
        const at = library.placeOf(position)
        notes.select(at, library.placeOf(position + length) - at)
    }
    function followLink(text: string) { canvas.finish(); library.followLink(text); focusNotes() }
    function step(direction: int) { canvas.finish(); library.step(direction); focusNotes() }
    function openLast() { library.openLast(Settings.lastBoard) }
    function closePopups() { library.notes.endLinking(); if (pages.item) pages.item.close() }
    function showPages(anchor: Item) { canvas.finish(); pages.active = true; pages.item.parent = anchor; pages.item.open() }

    onVisibleChanged: if (visible) refocus(); else flush()

    Shortcut { enabled: view.visible; sequence: "Alt+Left"; onActivated: view.step(-1) }
    Shortcut { enabled: view.visible; sequence: "Alt+Right"; onActivated: view.step(1) }
    Shortcut { enabled: view.visible; sequence: "Ctrl+\\"; onActivated: view.toggleNotes() }
    Shortcut { enabled: view.visible; sequences: [StandardKey.Save]; onActivated: view.save() }

    BoardLibrary {
        id: library
        onBoardChanged: {
            Settings.lastBoard = boardId
            if (view.shownPage !== boardId) {
                if (view.shownPage !== "") {
                    notes.turnPage()
                    turnDrawing.restart()
                }
                view.shownPage = boardId
                settling.restart()
                Qt.callLater(surface.canvas.zoomToFit)
            }
        }
    }
    property string shownPage: ""
    // A tiling desktop resizes a new window just after it appears; the drawing should still fit.
    Timer { id: settling; interval: 1500 }
    function resized() { if (settling.running && !pen.active) Qt.callLater(surface.canvas.zoomToFit) }

    readonly property bool stacked: width < 760
    readonly property real along: stacked ? height : width
    readonly property real cut: Math.round(Math.max(stacked ? 120 : 220, Math.min(along - (stacked ? 160 : 260), along * (dragged >= 0 ? dragged : Settings.notesShare))))
    property real dragged: -1 // where the divider is while it is being dragged
    // Hiding slides the writing out as it is; reflowing it on the way would look restless.
    property real shown: Settings.notesHidden ? 0 : 1
    Behavior on shown { NumberAnimation { duration: 300; easing.type: Easing.InOutCubic } }
    readonly property real edge: cut * shown
    NumberAnimation { id: turnDrawing; target: surface; property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutQuad }

    WritingArea {
        id: notes
        x: view.stacked ? 0 : view.edge - view.cut
        y: view.stacked ? view.edge - view.cut : 0
        visible: view.shown > 0
        enabled: !Settings.notesHidden
        opacity: view.shown
        width: view.stacked ? view.width : view.cut
        height: view.stacked ? view.cut : view.height
        clip: true
        markdown: library.notes
        placeholder: qsTr("Think out loud…")
        sideMargin: 32
        titled: true
        library: view.library
        onLinkWanted: text => view.followLink(text)
        onPageWanted: id => view.openPage(id)
        onTyped: view.edited()
        Component.onCompleted: library.notes.item = editor
    }

    Item {
        id: drawing
        x: view.stacked ? 0 : view.edge + view.shown
        y: view.stacked ? view.edge + view.shown : 0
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

        PointHandler { id: pen } // only watches; hides the hint as soon as a stroke begins
        InkText {
            anchors.centerIn: parent
            visible: library.document.empty && library.editable && !pen.active && !surface.editingText
            text: qsTr("draw something")
            color: Theme.rule
            font.pixelSize: 26
        }

        BoardTools {
            // Smaller when there is little room; clear of the gear when that is below the notes.
            readonly property real start: view.stacked ? 64 : 64 - 52 * view.shown
            anchors { bottom: parent.bottom; bottomMargin: 16 }
            transformOrigin: Item.BottomLeft
            scale: Math.min(1, (parent.width - start - 12) / width)
            x: Math.max(start, (parent.width - width * scale) / 2)
            canvas: surface.canvas
            document: library.document
            visible: library.editable
        }

        IconButton {
            anchors { left: parent.left; top: parent.top; margins: 8 }
            icon.name: Settings.notesHidden ? "shownotes" : "hidenotes"
            iconSize: 24
            rotation: view.stacked ? 90 : 0
            text: Settings.notesHidden ? qsTr("Show the writing (Ctrl+\\)") : qsTr("Hide the writing (Ctrl+\\)")
            onClicked: view.toggleNotes()
        }
    }

    // Between them, to drag; a double click puts it back.
    Item {
        id: divider
        readonly property bool lit: grip.containsMouse || grip.pressed
        visible: view.shown > 0
        x: view.stacked ? 0 : view.edge - 5
        y: view.stacked ? view.edge - 5 : 0
        width: view.stacked ? view.width : 11
        height: view.stacked ? 11 : view.height
        Rectangle {
            property real thickness: divider.lit ? 3 : 1
            anchors.centerIn: parent
            width: view.stacked ? parent.width : thickness
            height: view.stacked ? thickness : parent.height
            color: divider.lit ? Theme.accent : Theme.rule
            Behavior on thickness { NumberAnimation { duration: 120 } }
            Behavior on color { ColorAnimation { duration: 120 } }
        }
        MouseArea {
            id: grip
            property real grabbedAt: 0 // so that it does not jump to the pointer
            anchors.fill: parent
            enabled: !Settings.notesHidden
            hoverEnabled: true
            preventStealing: true
            cursorShape: view.stacked ? Qt.SplitVCursor : Qt.SplitHCursor
            function along(mouse): real {
                const at = mapToItem(view, mouse.x, mouse.y)
                return view.stacked ? at.y : at.x
            }
            onPressed: mouse => grabbedAt = along(mouse) - view.edge
            onPositionChanged: mouse => {
                if (grip.pressed && !putBack.running)
                    view.dragged = Math.max(0, (along(mouse) - grabbedAt) / view.along)
            }
            onReleased: {
                if (putBack.running || view.dragged < 0)
                    return
                if (view.dragged * view.along < (view.stacked ? 60 : 120))
                    view.toggleNotes() // pushed all the way: out of sight
                else
                    Settings.notesShare = view.dragged
                view.dragged = -1
            }
            onCanceled: view.dragged = -1
            onDoubleClicked: { putBack.from = view.cut / view.along; putBack.restart() }
            NumberAnimation {
                id: putBack
                target: view
                property: "dragged"
                to: 0.4
                duration: 260
                easing.type: Easing.InOutCubic
                onFinished: { Settings.notesShare = 0.4; view.dragged = -1 }
            }
        }
    }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        anchors { top: parent.top; topMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, 640)
        height: problemColumn.implicitHeight + 20
        visible: library.message !== "" || library.linkProblem !== ""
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
                    : library.message || library.linkProblem
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("keep what I see here"); onClicked: { surface.canvas.finish(); library.keepMine(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("use the file on disk"); onClicked: { surface.canvas.finish(); library.useDisk(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.SaveFailed; text: qsTr("try again"); onClicked: { view.flush(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.message === ""; text: qsTr("okay"); onClicked: { library.forgetLinkProblem(); view.focusNotes() } }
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
