import QtQuick
import QtQuick.Controls.Basic

// Lined paper with a text editor on it. What the text is and where it is kept is up to
// whoever attaches `editor` to a MarkdownEditor.
Item {
    id: area

    readonly property alias editor: editor
    property MarkdownEditor markdown: null // styled to match the theme
    property string placeholder
    property bool titled: false // the first line is a title, so the placeholder belongs below it
    property real sideMargin: 48
    property BoardLibrary library: null // whose pages the text can link to, if any
    signal linkWanted(string text)
    signal pageWanted(string id)
    signal typed() // the user pressed a key that writes

    function scrollToTop() { page.contentY = 0 }
    function turnPage() { turning.restart() }
    function select(position: int, length: int) {
        editor.select(position, position + length)
        editor.forceActiveFocus()
    }

    NumberAnimation { id: turning; target: editor; property: "opacity"; from: 0; to: 1; duration: 140; easing.type: Easing.OutQuad }

    // Read through properties, so a theme change recolours the text.
    readonly property color markerColor: Theme.marker
    readonly property color accentColor: Theme.accent
    function recolour() { if (markdown) markdown.setColors(markerColor, accentColor) }
    onMarkerColorChanged: recolour()
    onAccentColorChanged: recolour()
    Binding { target: area.markdown; property: "lineHeight"; value: Theme.lineHeight; when: area.markdown !== null }
    Binding { target: area.markdown; property: "textSize"; value: Theme.textSize; when: area.markdown !== null }
    Component.onCompleted: recolour()

    Paper {
        anchors.fill: page
        style: Settings.paperStyle
        lineHeight: Theme.lineHeight
        contentY: page.contentY
        columnX: editor.x
        columnWidth: editor.width
    }

    Flickable {
        id: page
        anchors { fill: parent; topMargin: 12 }
        contentWidth: width
        contentHeight: Math.max(height, editor.height + height / 3, pageLinks.item ? pageLinks.item.bottomEdge : 0)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}

        function reveal(r) {
            const margin = Theme.lineHeight
            if (r.y < contentY)
                contentY = r.y
            else if (r.y + r.height > contentY + height - margin)
                contentY = r.y + r.height - height + margin
        }

        TapHandler { onTapped: editor.forceActiveFocus() }

        TextEdit {
            id: editor
            width: Math.max(80, Math.min(page.width - 2 * area.sideMargin, Theme.columnWidth))
            height: Math.max(implicitHeight, page.height)
            anchors.horizontalCenter: parent.horizontalCenter
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: Theme.ink
            font { family: Theme.family; pixelSize: Theme.textSize }
            selectByMouse: true
            persistentSelection: true
            selectionColor: Theme.selection
            selectedTextColor: color
            focus: true
            onCursorRectangleChanged: page.reveal(cursorRectangle)
            Keys.onPressed: event => {
                event.accepted = false
                if (event.text !== "" && !(event.modifiers & (Qt.ControlModifier | Qt.AltModifier)))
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
                y: {
                    if (!area.titled || !visible)
                        return Theme.lineHeight - height
                    const caret = editor.positionToRectangle(editor.length)
                    return caret.y + caret.height - height
                }
                text: area.placeholder
                color: Theme.faint
                font.pixelSize: Theme.textSize
            }
        }

        Loader {
            id: pageLinks
            active: area.library !== null
            x: editor.x
            width: editor.width
            height: editor.height
            sourceComponent: NoteLinks {
                editor: area.editor
                library: area.library
                scroller: page
                onLinkWanted: text => area.linkWanted(text)
                onPageWanted: id => area.pageWanted(id)
            }
        }
    }
}
