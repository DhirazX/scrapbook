import QtQuick
import QtQuick.Controls.Basic

// A page: notes and a whiteboard side by side, or above each other in a narrow window.
Item {
    id: view

    readonly property alias library: library
    readonly property alias canvas: surface.canvas

    // False if something is still unsaved.
    function flush(): bool {
        const pictures = canvas.finishPictures()
        return library.flush() && pictures
    }
    // Saves, half-typed text included, without interrupting anything.
    function save() { surface.syncDraft(); library.flush() }
    // For the export panel, with everything half done finished first.
    function subject(): var {
        canvas.finishPictures()
        return { name: library.name, notes: notes.editor.text, document: library.document, pictureFolder: library.pictureFolder, day: false,
                 what: boardHidden ? Exporter.Writing : notesHidden ? Exporter.Drawing : Exporter.Both }
    }
    function refresh() { surface.syncDraft(); library.refresh() }
    // The writing, or the drawing while the writing is hidden: hidden things never get keys.
    function focusNotes() {
        if (!visible || !enabled) // disabled while something lies over it
            return
        if (Settings.notesHidden)
            canvas.forceActiveFocus()
        else
            notes.editor.forceActiveFocus()
    }
    function choose(sides: int) {
        if (sides !== shownSides)
            showSides(sides)
        focusNotes()
    }
    // As they stand in the switch at the top: the writing, both, the whiteboard.
    function chooseNext() { choose(boardHidden ? Settings.Both : notesHidden ? Settings.WritingOnly : Settings.DrawingOnly) }
    // Each page remembers what it shows.
    readonly property bool notesHidden: Settings.drawingOnly.includes(library.boardId)
    readonly property bool boardHidden: Settings.writingOnly.includes(library.boardId)
    readonly property int shownSides: boardHidden ? Settings.WritingOnly : notesHidden ? Settings.DrawingOnly : Settings.Both
    function showSides(sides: int) {
        canvas.finish()
        sliding.restart()
        Settings.setSides(library.boardId, sides)
    }
    // A picture pasted or dropped into the writing must not vanish out of sight.
    Connections { target: surface.canvas; function onPicturesChanged() { if (surface.canvas.addingPictures && view.boardHidden) view.showSides(Settings.Both) } }
    // Back to whichever side was in use, after a popup.
    property bool drawingLast: false
    function refocus() { if (visible && enabled && drawingLast && !boardHidden) canvas.forceActiveFocus(); else focusNotes() }
    Connections { target: notes.editor; function onActiveFocusChanged() { if (notes.editor.activeFocus) view.drawingLast = false } }
    Connections { target: surface.canvas; function onActiveFocusChanged() { if (surface.canvas.activeFocus) view.drawingLast = true } }
    function newPage() {
        canvas.finishPictures()
        if (library.newBoard())
            canvas.tool = BoardCanvas.Pen
        focusNotes()
    }
    function openPage(id: string) { canvas.finishPictures(); library.openBoard(id); focusNotes() }
    function show(id: string, position: int, length: int) {
        openPage(id)
        if (library.boardId !== id)
            return
        if (position < 0) {
            if (length > 0 && boardHidden) // found on the drawing
                showSides(Settings.Both)
            return
        }
        if (notesHidden)
            showSides(Settings.Both)
        const at = library.placeOf(position)
        notes.select(at, library.placeOf(position + length) - at)
    }
    function followLink(text: string) { canvas.finishPictures(); library.followLink(text); focusNotes() }
    function step(direction: int) { canvas.finishPictures(); library.step(direction); focusNotes() }
    function openLast() { library.openLast(Settings.lastBoard) }
    // Any page, open or not. "" or why it could not be done.
    function rename(id: string, name: string): string { canvas.finish(); return library.rename(id, name) }
    function duplicate(id: string): string { canvas.finishPictures(); const sides = Settings.sidesOf(id), problem = library.duplicate(id); if (problem === "") Settings.setSides(library.boardId, sides); return problem }
    function trash(id: string): string { canvas.finishPictures(); return library.trash(id) }

    // Made when first asked for: the dialogs would slow every launch down.
    property var pictureDialog: null
    function choosePictures() {
        if (!library.editable)
            return
        canvas.finish()
        if (!pictureDialog) {
            pictureDialog = Qt.createQmlObject("import QtQuick.Dialogs\nFileDialog { property string page; fileMode: FileDialog.OpenFiles }", view, "PicturePicker")
            pictureDialog.title = qsTr("Add pictures")
            pictureDialog.nameFilters = [qsTr("Pictures") + " (*.png *.jpg *.jpeg *.webp *.gif *.svg *.bmp *.PNG *.JPG *.JPEG *.WEBP *.GIF *.SVG *.BMP)"]
            pictureDialog.accepted.connect(() => canvas.addPictures(pictureDialog.selectedFiles, pictureDialog.page))
        }
        pictureDialog.page = library.boardId // the pictures are for this one, whatever is opened meanwhile
        pictureDialog.open()
    }

    onVisibleChanged: if (visible) refocus(); else { canvas.finish(); library.flush() }

    Shortcut { enabled: view.enabled; sequences: Theme.keys.previous; onActivated: view.step(-1) }
    Shortcut { enabled: view.enabled; sequences: Theme.keys.next; onActivated: view.step(1) }
    Shortcut { enabled: view.enabled; sequences: Theme.keys.layout; onActivated: view.chooseNext() }
    Shortcut { enabled: view.enabled; sequences: [StandardKey.Save]; onActivated: view.save() }

    BoardLibrary {
        id: library
        onBoardChanged: {
            Settings.lastBoard = boardId
            notes.arrive(boardId, false)
            if (view.shownPage !== boardId) {
                if (view.shownPage !== "") {
                    notes.turnPage()
                    turnDrawing.restart()
                }
                view.shownPage = boardId
                strip.drop()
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
    // Turning to a page that shows something else does not slide.
    Timer { id: sliding; interval: 50 }
    property real shown: notesHidden ? 0 : 1
    Behavior on shown { enabled: sliding.running; NumberAnimation { duration: 300; easing.type: Easing.InOutCubic } }
    property real boardShown: boardHidden ? 0 : 1
    Behavior on boardShown { enabled: sliding.running; NumberAnimation { duration: 300; easing.type: Easing.InOutCubic } }
    readonly property real edge: cut * shown
    readonly property real drawingAt: edge + shown + (along - edge) * (1 - boardShown)
    NumberAnimation { id: turnDrawing; target: surface; property: "opacity"; from: 0; to: 1; duration: 180; easing.type: Easing.OutQuad }

    PictureCatcher {
        x: notes.x
        y: notes.y
        width: notes.width
        height: notes.height
        enabled: notes.enabled
        canvas: surface.canvas
    }
    WritingArea {
        id: notes
        pictures: surface.canvas
        besideBoard: !view.boardHidden
        // Takes the whole page at once, under the drawing that slides away.
        readonly property real size: view.boardHidden ? view.along : view.cut
        x: view.stacked ? 0 : view.edge - view.cut
        y: view.stacked ? view.edge - view.cut : 0
        visible: view.shown > 0
        enabled: !view.notesHidden
        opacity: view.shown
        width: view.stacked ? view.width : size
        height: view.stacked ? size : view.height
        clip: true
        markdown: library.notes
        placeholder: qsTr("Think out loud…")
        sideMargin: view.boardHidden ? 52 : 32
        titled: true
        library: view.library
        onLinkWanted: text => view.followLink(text)
        onTyped: strip.tuck()
        onPageWanted: id => view.openPage(id)
        Component.onCompleted: library.notes.item = editor
    }

    Item {
        id: drawing
        x: view.stacked ? 0 : view.drawingAt
        y: view.stacked ? view.drawingAt : 0
        width: view.stacked ? view.width : view.width - view.edge - view.shown
        height: view.stacked ? view.height - view.edge - view.shown : view.height
        visible: view.boardShown > 0
        enabled: !view.boardHidden
        clip: true
        onWidthChanged: view.resized()
        onHeightChanged: view.resized()

        Rectangle { anchors.fill: parent; visible: view.boardShown < 1; color: Theme.paper } // over the writing
        BoardCanvasView {
            id: surface
            anchors.fill: parent
            canvas.document: library.document
            canvas.pictureFolder: library.pictureFolder
            canvas.page: library.boardId
            canvas.onPictureWanted: view.choosePictures()
            canvas.editable: library.editable
            canvas.palette: Theme.boardColors
            canvas.accent: Theme.accent
            canvas.fontFamily: Theme.drawingFamily
        }

        // Shapes are drawn by the graphics card; Qt's software fallback would show nothing.
        InkText {
            anchors { horizontalCenter: parent.horizontalCenter; top: parent.top; topMargin: 90 }
            visible: GraphicsInfo.api === GraphicsInfo.Software
            text: qsTr("Drawings can't be shown without graphics acceleration.\nThey are still saved.")
            horizontalAlignment: Text.AlignHCenter
            color: Theme.faint
            font.pixelSize: Theme.px(16)
        }

        PointHandler { id: pen } // only watches; hides the hint as soon as a stroke begins
        InkText {
            anchors.centerIn: parent
            visible: library.document.empty && library.editable && !surface.canvas.addingPictures && !pen.active && !surface.editingText
            text: qsTr("draw something")
            color: Theme.rule
            font.pixelSize: Theme.px(26)
        }

        BoardTools {
            // Smaller when there is little room.
            readonly property real start: 12
            anchors { bottom: parent.bottom; bottomMargin: 16 }
            transformOrigin: Item.BottomLeft
            scale: Math.min(1, (parent.width - start - 12) / width)
            x: Math.max(start, (parent.width - width * scale) / 2)
            canvas: surface.canvas
            document: library.document
            visible: library.editable
            onPictureWanted: view.choosePictures()
        }

        // Where a picture being dragged will go, also when it is held over the notes.
        Rectangle {
            anchors { fill: parent; margins: 6 }
            visible: opacity > 0
            opacity: surface.canvas.pictureOver ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 120 } }
            radius: 12
            color: "transparent"
            border { width: 2; color: Theme.accent }
        }
        // Only for those that take a moment.
        InkText {
            property bool late: false
            Timer { running: surface.canvas.addingPictures; interval: 400; onTriggered: parent.late = true; onRunningChanged: if (running) parent.late = false }
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 76 }
            visible: late && surface.canvas.addingPictures
            text: qsTr("adding a picture…")
            color: Theme.faint
            font.pixelSize: Theme.px(17)
        }
    }

    // Between them, to drag; a double click puts it back.
    Item {
        id: divider
        readonly property bool lit: grip.containsMouse || grip.pressed
        visible: view.shown > 0 && view.boardShown > 0
        x: view.stacked ? 0 : view.drawingAt - 6
        y: view.stacked ? view.drawingAt - 6 : 0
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
            enabled: !view.notesHidden && !view.boardHidden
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
                    view.choose(Settings.DrawingOnly) // pushed all the way: out of sight
                else if (view.dragged * view.along > view.along - (view.stacked ? 60 : 120))
                    view.choose(Settings.WritingOnly)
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

    // There when a page is opened, and out of the way once something is done on it.
    // The handlers belong to the text and the drawing: these keep presses from what is behind them.
    PointHandler { parent: notes.editor; onActiveChanged: if (active) strip.tuck() }
    PointHandler { parent: surface.canvas; onActiveChanged: if (active) strip.tuck() }
    SidesSwitch {
        id: strip
        anchors { top: parent.top; right: parent.right; rightMargin: 12 }
        visible: problemText.text === ""
        shown: view.shownSides
        more: view.boardHidden && !library.document.empty
        onPicked: sides => view.choose(sides)
    }

    // Problems with saving stay visible until they are dealt with.
    Rectangle {
        anchors { top: parent.top; topMargin: 8; horizontalCenter: parent.horizontalCenter }
        width: Math.min(parent.width - 48, 640)
        height: problemColumn.implicitHeight + 20
        visible: problemText.text !== ""
        color: Theme.selection
        radius: 8
        Column {
            id: problemColumn
            anchors { left: parent.left; right: parent.right; verticalCenter: parent.verticalCenter; margins: 14 }
            InkText {
                id: problemText
                width: parent.width
                wrapMode: Text.Wrap
                font.pixelSize: Theme.px(17)
                text: library.state === BoardLibrary.SaveFailed
                    ? qsTr("Not saved: %1 Your page is still here.").arg(library.message)
                    : library.message || library.linkProblem || surface.canvas.pictureProblem
            }
            Row {
                spacing: 12
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("keep what I see here"); onClicked: { surface.canvas.finish(); library.keepMine(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.Conflict; text: qsTr("use the file on disk"); onClicked: { surface.canvas.finish(); library.useDisk(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.state === BoardLibrary.SaveFailed; text: qsTr("try again"); onClicked: { view.flush(); view.focusNotes() } }
                TextButton { highlighted: true; visible: library.message === ""; text: qsTr("okay"); onClicked: { library.forgetLinkProblem(); surface.canvas.forgetPictureProblem(); view.refocus() } }
            }
        }
    }
}
