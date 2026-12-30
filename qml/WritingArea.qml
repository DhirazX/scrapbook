import QtQuick
import QtQuick.Controls.Basic

// Lined paper with a text editor on it. What the text is and where it is kept is up to
// whoever attaches `editor` to a MarkdownEditor.
Item {
    id: area

    readonly property alias editor: editor
    readonly property alias contentY: page.contentY
    property MarkdownEditor markdown: null // styled to match the theme
    property string placeholder
    property bool plain: false // text without Markdown
    property bool titled: false // the first line is a title, so the placeholder belongs below it
    property real sideMargin: 48
    property Component head: null // above the text, and scrolls with it
    property real headHeight: 0
    readonly property bool headGone: headHeight > 0 && page.contentY > headHeight * 0.75
    property BoardLibrary library: null // whose pages the text can link to, if any
    property BoardCanvas pictures: null // where a picture pasted here goes, if anywhere
    property bool besideBoard: false // which selected text can be dragged to
    signal linkWanted(string text)
    signal pageWanted(string id)
    signal typed() // the user pressed a key that writes

    // Called with what is now shown. It is seen from the top, unless it was edited since the app was
    // started: then from there. The caret of a text only looked at waits unseen at its end, and
    // the view stays where it is until the caret is used.
    property string shown: ""
    property var places: ({})
    function arrive(what: string, atEnd: bool) {
        if (what === shown)
            return // only a newer version of it
        shown = what
        page.resting = places[what] === undefined && !atEnd
        page.contentY = 0
        if (page.resting)
            return
        editor.cursorPosition = Math.min(editor.length, places[what] ?? editor.length)
        const r = editor.cursorRectangle
        if (editor.y + r.y + r.height > page.height - 2 * Theme.lineHeight) // else all of it is in sight from the top
            page.contentY = Math.max(0, Math.min(page.contentHeight - page.height, editor.y + r.y - page.height / 2))
        page.reveal(r)
    }
    function showCaret() { page.resting = false; page.reveal(editor.cursorRectangle) }
    function keepPlace(what: string) { if (what === shown) places[what] = editor.cursorPosition }
    Connections {
        target: area.markdown
        property real seenFrom
        function onLoadStarted() { seenFrom = page.contentY; page.still = true }
        function onLoadEnded() {
            page.contentY = Math.max(0, Math.min(page.contentHeight - page.height, seenFrom))
            page.still = false
        }
        function onEdited() { if (editor.activeFocus) Qt.callLater(area.keepPlace, area.shown) }
        function onCaretUsed() { area.showCaret() }
    }
    function turnPage() { turning.restart() }
    function select(position: int, length: int) {
        editor.select(position, position + length)
        editor.forceActiveFocus()
        showCaret()
    }

    // A step larger (1), smaller (-1) or back to normal (0), with what is being read staying put.
    function zoom(direction: int) {
        const caret = editor.cursorRectangle
        const seen = caret.y + editor.y + caret.height > page.contentY && caret.y + editor.y < page.contentY + page.height
        const at = editor.activeFocus && seen ? editor.cursorPosition : editor.positionAt(0, page.contentY - editor.y + 1)
        const before = editor.positionToRectangle(at).y - page.contentY
        page.still = true
        const top = page.contentY
        if (Settings.zoomWriting(direction) && top > 0)
            page.contentY = Math.max(0, Math.min(page.contentHeight - page.height, editor.positionToRectangle(at).y - before))
        page.still = false
        if (zooming.item)
            zooming.item.flash()
    }
    Shortcut { enabled: editor.activeFocus; sequences: ["Ctrl++", "Ctrl+=", "Ctrl+Shift+="]; onActivated: area.zoom(1) }
    Shortcut { enabled: editor.activeFocus; sequences: ["Ctrl+-", "Ctrl+_"]; onActivated: area.zoom(-1) }
    Shortcut { enabled: editor.activeFocus; sequence: "Ctrl+0"; onActivated: area.zoom(0) }

    NumberAnimation { id: turning; targets: [editor, top, boxes]; property: "opacity"; from: 0; to: 1; duration: 140; easing.type: Easing.OutQuad }

    // Read through properties, so a theme change recolours the text.
    readonly property color markerColor: Theme.marker
    readonly property color accentColor: Theme.accent
    function recolour() { if (markdown) markdown.setColors(markerColor, accentColor) }
    onMarkerColorChanged: recolour()
    onAccentColorChanged: recolour()
    Binding { target: area.markdown; property: "lineHeight"; value: Theme.lineHeight; when: area.markdown !== null }
    Binding { target: area.markdown; property: "textSize"; value: Theme.writingSize; when: area.markdown !== null }
    Component.onCompleted: recolour()

    Paper {
        anchors.fill: page
        style: Settings.paperStyle
        lineHeight: Theme.lineHeight
        contentY: page.contentY - editor.y
        columnX: editor.x
        columnWidth: editor.width
    }

    Flickable {
        id: page
        anchors { fill: parent; topMargin: 12 }
        contentWidth: width
        contentHeight: Math.max(height, editor.y + editor.implicitHeight + height / 3, pageLinks.item ? editor.y + pageLinks.item.bottomEdge : 0)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}
        SmoothScroll { flick: page; bar: page.ScrollBar.vertical }

        property bool still: false
        property bool resting: false // see arrive()
        function reveal(r) {
            if (still || resting)
                return
            const margin = Theme.lineHeight
            const top = r.y < margin / 2 ? 0 : editor.y + r.y // the first line brings the head along
            const bottom = editor.y + r.y + r.height
            if (top < contentY && bottom < contentY + height)
                contentY = top
            else if (bottom > contentY + height - margin)
                contentY = bottom - height + margin
        }

        TapHandler { onTapped: editor.forceActiveFocus() }

        Loader {
            id: top
            x: editor.x
            width: editor.width
            height: area.headHeight
            sourceComponent: area.head
        }

        TextEdit {
            id: editor
            y: area.headHeight
            width: Math.max(80, Math.min(page.width - 2 * area.sideMargin, Theme.columnWidth || Infinity))
            height: Math.max(implicitHeight, page.height - y)
            anchors.horizontalCenter: parent.horizontalCenter
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Theme.ink
            font { family: Theme.family; pixelSize: Theme.writingSize }
            selectByMouse: true
            persistentSelection: true
            selectionColor: Theme.selection
            selectedTextColor: color
            focus: true
            onCursorRectangleChanged: page.reveal(cursorRectangle)
            onCursorPositionChanged: if (page.resting && !page.still && activeFocus) area.showCaret()
            Keys.onPressed: event => {
                // Arrows start from what is seen, not from a caret far below.
                if (page.resting && editor.y + cursorRectangle.y > page.contentY + page.height && !(event.modifiers & Qt.ControlModifier)
                        && [Qt.Key_Up, Qt.Key_Down, Qt.Key_Left, Qt.Key_Right].includes(event.key))
                    cursorPosition = positionAt(0, Math.max(0, page.contentY - y) + 1)
                event.accepted = event.matches(StandardKey.Paste) && area.pictures !== null && !readOnly && area.pictures.pastePictures()
                if (event.text !== "" && !(event.modifiers & (Qt.ControlModifier | (Shortcuts.mac ? Qt.MetaModifier : Qt.AltModifier)))) // Option writes on a Mac
                    area.typed()
            }

            cursorDelegate: Rectangle {
                id: caret
                width: 2
                radius: 1
                color: Theme.accent
                visible: editor.activeFocus && !editor.readOnly && lit
                property bool lit: true
                Timer {
                    id: blink
                    interval: 550
                    repeat: true
                    running: editor.activeFocus
                    onTriggered: caret.lit = !caret.lit
                }
                Connections {
                    target: editor
                    function onCursorRectangleChanged() { caret.lit = true; if (blink.running) blink.restart() }
                }
            }

            InkText {
                // Length first: reading a long text on every key would be slow.
                visible: area.titled ? editor.length > 0 && editor.length < 260 && /^[^\n]*\n$/.test(editor.text) : editor.length === 0
                // On the last line; Qt puts text four fifths down a line of fixed height.
                // An empty text reports the height of the font instead of its line.
                y: (editor.length === 0 ? Theme.lineHeight : editor.contentHeight) - Theme.lineHeight / 5 - baselineOffset
                text: area.placeholder
                color: Theme.faint
                font { family: Theme.family; pixelSize: Theme.writingSize }
            }
        }

        // Made once the page is on screen, to keep startup fast.
        property bool drawn: false
        Connections { target: !page.drawn ? area.Window.window : null; function onFrameSwapped() { page.drawn = true } }
        Loader {
            id: pageLinks
            active: area.library !== null && page.drawn
            x: editor.x
            y: editor.y
            width: editor.width
            height: editor.height
            sourceComponent: NoteLinks {
                editor: area.editor
                library: area.library
                scroller: page
                onPageWanted: id => area.pageWanted(id)
            }
        }

        Loader {
            active: area.markdown !== null && page.drawn
            anchors.fill: editor
            sourceComponent: LinkFollower {
                editor: area.editor
                markdown: area.markdown
                onPageWanted: text => area.linkWanted(text)
            }
        }

        // Only where text is selected, and only beside a board: dragging it there copies it.
        // A plain click does what it does anywhere else. All other presses go to the text.
        MouseArea {
            id: selected
            anchors.fill: editor
            enabled: area.besideBoard && editor.selectionStart !== editor.selectionEnd
            preventStealing: true
            property bool lifted: false
            property point from
            function holds(x: real, y: real): bool {
                const at = editor.positionAt(x, y)
                if (at < editor.selectionStart || at > editor.selectionEnd)
                    return false
                const r = editor.positionToRectangle(at)
                return y >= r.y && y <= r.y + r.height && Math.abs(x - r.x) <= Theme.writingSize
                    && !(at === editor.selectionStart && x < r.x) && !(at === editor.selectionEnd && x > r.x)
            }
            onPressed: mouse => {
                lifted = false
                from = Qt.point(mouse.x, mouse.y)
                mouse.accepted = mouse.modifiers === Qt.NoModifier && holds(mouse.x, mouse.y)
            }
            onPositionChanged: mouse => {
                if (lifted || Math.hypot(mouse.x - from.x, mouse.y - from.y) < Application.styleHints.startDragDistance)
                    return
                lifted = true
                chip.words = editor.selectedText
                chip.grabToImage(picture => {
                    if (!pressed)
                        return // let go already
                    chip.Drag.imageSource = picture.url
                    chip.Drag.mimeData = { "application/x-scrapbook-words": "1", "text/plain": chip.words }
                    chip.Drag.active = true // begins only once the picture is loaded
                })
            }
            onReleased: chip.Drag.active = false // let go before it began
            onClicked: mouse => {
                if (lifted)
                    return
                const at = editor.positionAt(mouse.x, mouse.y)
                editor.forceActiveFocus()
                editor.deselect()
                editor.cursorPosition = at
            }
        }
        Rectangle { // what is seen under the pointer meanwhile
            id: chip
            property string words
            visible: false
            width: Math.min(240, label.implicitWidth + 24)
            height: 34
            radius: 8
            color: Theme.card
            border.color: Theme.rule
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: Qt.CopyAction
            Drag.hotSpot: Qt.point(12, 17)
            Drag.onDragFinished: Drag.active = false // ready for the next
            InkText {
                id: label
                anchors { left: parent.left; right: parent.right; margins: 12; verticalCenter: parent.verticalCenter }
                text: chip.words.slice(0, 80).replace(/\s+/g, " ").trim()
                elide: Text.ElideRight
                font.pixelSize: Theme.px(16)
            }
        }

        // Above the links, for the shape of the pointer.
        TaskBoxes {
            id: boxes
            anchors.fill: editor
            visible: !area.plain
            enabled: visible
            markdown: area.markdown
            viewTop: page.contentY - editor.y
            viewHeight: page.height
            lineColor: Theme.faint
            tickColor: Theme.accent
            selectionColor: editor.selectionColor
            onClicked: position => {
                page.still = true // wherever the caret is, it is not what was clicked
                area.markdown.toggleTask(position)
                page.still = false
            }
        }
    }

    // Over everything, so that these come before scrolling. All else goes through.
    // Made once the page is on screen, too.
    Loader {
        id: zooming
        anchors.fill: parent
        active: page.drawn
        sourceComponent: Item {
            function flash() { fading.restart() }
            WheelHandler {
                property real turned: 0
                acceptedModifiers: Qt.ControlModifier
                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                target: null
                onWheel: event => {
                    if (event.phase === Qt.ScrollMomentum)
                        return
                    // A touchpad sends many small ones; a step is as much as one notch of a wheel.
                    const by = event.angleDelta.y
                    turned = by * turned < 0 ? by : turned + by
                    if (Math.abs(turned) < 120)
                        return
                    area.zoom(turned > 0 ? 1 : -1)
                    turned = 0
                }
            }
            PinchHandler {
                property real from: 1
                target: null
                onActiveChanged: from = 1
                onActiveScaleChanged: {
                    if (activeScale > from * 1.15 || activeScale < from / 1.15) {
                        area.zoom(activeScale > from ? 1 : -1)
                        from = activeScale
                    }
                }
            }
            Rectangle {
                id: badge
                anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 22 }
                width: percent.implicitWidth + 26
                height: percent.implicitHeight + 10
                radius: 10
                color: Theme.card
                border.color: Theme.rule
                opacity: 0
                visible: opacity > 0
                InkText { id: percent; anchors.centerIn: parent; text: Settings.writingZoom + "%"; font.pixelSize: Theme.px(18) }
                SequentialAnimation {
                    id: fading
                    PropertyAction { target: badge; property: "opacity"; value: 1 }
                    PauseAnimation { duration: 800 }
                    NumberAnimation { target: badge; property: "opacity"; to: 0; duration: 260; easing.type: Easing.InQuad }
                }
            }
        }
    }
}
