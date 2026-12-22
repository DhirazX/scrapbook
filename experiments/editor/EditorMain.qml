import QtQuick
import QtQuick.Controls.Basic
import EditorExperiment

ApplicationWindow {
    id: window
    width: 1000
    height: 1000
    visible: true
    title: "editor experiment"
    color: "#fbf6ec"

    required property string initialText
    readonly property int lineHeight: 38
    property alias editor: editor

    Flickable {
        id: page
        anchors { fill: parent; topMargin: 20 }
        contentWidth: width
        contentHeight: Math.max(height, editor.height + 200)
        boundsBehavior: Flickable.StopAtBounds
        clip: true
        ScrollBar.vertical: ScrollBar {}

        function reveal(r) {
            if (r.y < contentY)
                contentY = r.y
            else if (r.y + r.height > contentY + height - 60)
                contentY = r.y + r.height - height + 60
        }

        // Ruled paper: only the visible rules exist, and they scroll with the text.
        Repeater {
            model: Math.ceil(page.height / window.lineHeight) + 1
            Rectangle {
                required property int index
                x: editor.x - 24
                y: (Math.floor(page.contentY / window.lineHeight) + index + 1) * window.lineHeight
                width: editor.width + 48
                height: 1
                color: "#e4dccb"
            }
        }

        TextEdit {
            id: editor
            width: Math.min(page.width - 96, 720)
            anchors.horizontalCenter: parent.horizontalCenter
            wrapMode: TextEdit.Wrap
            textFormat: TextEdit.PlainText
            color: "#2f2a26"
            font.pixelSize: 22
            selectByMouse: true
            selectionColor: "#f0cdb8"
            selectedTextColor: color
            focus: true
            onCursorRectangleChanged: page.reveal(cursorRectangle)
        }
    }

    MarkdownHighlighter {
        id: highlighter
        faint: "#b5ab9c"
        accent: "#c4623f"
        lineHeight: window.lineHeight
        target: editor.textDocument
    }

    Component.onCompleted: {
        highlighter.load(initialText)
        editor.cursorPosition = 0
        editor.forceActiveFocus()
    }
}
