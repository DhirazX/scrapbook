import QtQuick

// The board, with a real text editor laid over it while text is being typed.
Item {
    id: view
    readonly property alias canvas: board
    readonly property bool editingText: editor.visible
    // Hands over what has been typed so far without ending the typing.
    function syncDraft() { if (editor.visible) board.draftText(editor.text) }

    BoardCanvas {
        id: board
        anchors.fill: parent
        focus: true
        palette: Theme.boardColors
        accent: Theme.accent
        fontFamily: Theme.drawingFamily

        onTextEditRequested: (id, boardPos, text, fontSize, color) => editor.begin(id, boardPos, text, fontSize)
        onFinishTextRequested: editor.commit()
    }

    Item {
        anchors.fill: parent
        clip: true

        TextEdit {
            id: editor
            property string elementId
            property point boardPos
            property real fontSize: 28
            // The canvas lays text out at this size and scales it. Doing exactly the
            // same here is what keeps letters in place when editing starts and ends.
            readonly property int baseSize: 32
            // zoom is mentioned so that this follows every pan and zoom.
            readonly property point place: (board.zoom, board.toItem(boardPos))

            function begin(id, pos, text, size) {
                elementId = id
                boardPos = pos
                fontSize = size
                editor.text = text
                visible = true
                forceActiveFocus()
                cursorPosition = length
            }
            function commit() {
                if (!visible)
                    return
                const hadFocus = activeFocus // else a popup or button has it now, and keeps it
                draft.stop()
                Qt.inputMethod.commit() // half-typed Nepali and the like
                visible = false // first, so that losing focus does not commit again
                const typed = text
                const size = Qt.size(contentWidth * fontSize / baseSize, contentHeight * fontSize / baseSize)
                text = ""
                board.commitText(elementId, boardPos, typed, size)
                if (hadFocus)
                    board.forceActiveFocus()
            }

            onTextChanged: if (visible && !draft.running) draft.start()
            Timer { id: draft; interval: 250; onTriggered: board.draftText(editor.text) }

            visible: false
            x: place.x
            y: place.y
            transformOrigin: Item.TopLeft
            scale: board.zoom * fontSize / baseSize
            font { family: Theme.drawingFamily; pixelSize: baseSize }
            color: Theme.boardColors[board.color]
            textFormat: TextEdit.PlainText
            wrapMode: TextEdit.NoWrap
            selectByMouse: true
            selectionColor: Theme.selection
            selectedTextColor: color
            // Wide enough to click into while empty.
            width: Math.max(contentWidth, baseSize / 2)

            // Committing on focus loss, but not when only the window was left.
            onActiveFocusChanged: if (!activeFocus && visible && Window.active) commit()
            Keys.onEscapePressed: commit()
            Keys.onPressed: event => {
                // Shift+Enter would otherwise insert U+2028 instead of a line break.
                if ((event.key === Qt.Key_Return || event.key === Qt.Key_Enter) && (event.modifiers & Qt.ShiftModifier)) {
                    editor.remove(selectionStart, selectionEnd)
                    editor.insert(cursorPosition, "\n")
                    event.accepted = true
                }
            }

            cursorDelegate: Rectangle {
                id: caret
                width: 2 / editor.scale
                color: Theme.accent
                visible: editor.activeFocus && lit
                property bool lit: true
                Timer {
                    id: blink
                    interval: 550
                    repeat: true
                    running: editor.activeFocus && editor.visible
                    onTriggered: caret.lit = !caret.lit
                }
                Connections {
                    target: editor
                    function onCursorRectangleChanged() { caret.lit = true; if (blink.running) blink.restart() }
                }
            }
        }
    }
}
