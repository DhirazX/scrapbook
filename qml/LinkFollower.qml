import QtQuick
import QtQuick.Controls.Basic

// Links in the text it lies over, to pages and to the web: the pointer, the tooltip and the
// click that opens them.
Item {
    id: links
    required property TextEdit editor
    required property MarkdownEditor markdown
    signal pageWanted(string text)
    function openWeb(address: string) { Qt.openUrlExternally(address) }

    // The link whose words are really under this point, not just the nearest one.
    function linkUnder(x: real, y: real): var {
        const link = markdown.linkAt(editor.positionAt(x, y))
        if (link.start === undefined)
            return null
        const at = Math.max(link.from, Math.min(link.to, editor.positionAt(x, y))) // signs around it may have no width
        const r = editor.positionToRectangle(at)
        const off = x - r.x
        const near = y >= r.y && y <= r.y + r.height && Math.abs(off) <= Theme.writingSize
        return near && !(at === link.from && off < 0) && !(at === link.to && off > 0) ? link : null
    }

    HoverHandler {
        id: over
        property var link: null
        cursorShape: link !== null ? Qt.PointingHandCursor : Qt.IBeamCursor
        onPointChanged: {
            const found = hovered ? links.linkUnder(point.position.x, point.position.y) : null
            if (found?.start !== link?.start || found?.text !== link?.text)
                link = found
        }
        onHoveredChanged: if (!hovered) link = null
    }

    // A click opens a link, except one that is being edited: with the caret in it, a click
    // places the caret as usual. Ctrl+click always opens.
    TapHandler {
        // Of the text itself. On this layer above it, the handler would keep every press from
        // the text, and no click could place the caret or clear a selection.
        parent: links.editor
        property int caretBefore: 0
        acceptedButtons: Qt.LeftButton
        gesturePolicy: TapHandler.DragThreshold
        onPressedChanged: if (pressed) caretBefore = links.editor.cursorPosition // the editor moves it next
        onTapped: point => {
            const link = links.linkUnder(point.position.x, point.position.y)
            if (!link || point.modifiers & (Qt.ShiftModifier | Qt.AltModifier))
                return
            const editing = links.editor.activeFocus && caretBefore > link.start && caretBefore < link.end
            if (!editing || point.modifiers & Qt.ControlModifier)
                Qt.callLater(link.url ? links.openWeb : links.pageWanted, link.url || link.text) // once the editor is done with the click
        }
    }
    // A right click offers to copy it.
    TapHandler {
        parent: links.editor
        acceptedButtons: Qt.RightButton
        gesturePolicy: TapHandler.DragThreshold
        onTapped: point => {
            const link = links.linkUnder(point.position.x, point.position.y)
            if (!link)
                return
            menu.active = true
            menu.item.link = link
            menu.item.popup(links, point.position.x, point.position.y)
        }
    }
    Loader {
        id: menu
        active: false
        sourceComponent: Menu {
            id: choices
            property var link: ({})
            modal: true
            dim: false
            padding: 6
            width: 160
            enter: PopIn {}
            exit: null
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }
            component Choice: MenuItem {
                id: choice
                implicitHeight: 34
                leftPadding: 10
                background: Rectangle { radius: 7; color: choice.highlighted ? Theme.selection : "transparent" }
                contentItem: Row {
                    spacing: 11
                    SketchIcon { anchors.verticalCenter: parent.verticalCenter; name: choice.icon.name; size: 19; color: choice.highlighted ? Theme.accent : Theme.faint }
                    InkText { anchors.verticalCenter: parent.verticalCenter; text: choice.text; font.pixelSize: Theme.px(17) }
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
            }
            // A link to a page is copied as it is written, to be pasted into other notes.
            Choice { icon.name: "copy"; text: qsTr("copy link"); onTriggered: links.markdown.copyToClipboard(choices.link.url || "[[" + choices.link.text + "]]") }
            Choice { icon.name: "right"; text: qsTr("open"); onTriggered: Qt.callLater(choices.link.url ? links.openWeb : links.pageWanted, choices.link.url || choices.link.text) }
        }
    }
    Connections {
        target: links.markdown
        function onLinkFollowed(text) { Qt.callLater(links.pageWanted, text) }
        function onWebFollowed(address) { Qt.callLater(links.openWeb, address) }
    }

    // Made when first needed, to keep startup fast.
    Loader {
        id: hint
        active: false
        readonly property bool wanted: over.link !== null
        onWantedChanged: if (wanted) active = true
        sourceComponent: ToolTip {
            parent: links
            visible: hint.wanted && !menu.item?.visible
            delay: 600
            padding: 6
            horizontalPadding: 10
            onAboutToShow: {
                if (!over.link)
                    return
                const r = links.editor.positionToRectangle(over.link.from)
                x = r.x
                y = r.y + r.height + 4
                const address = over.link.url ?? ""
                label.text = address !== "" ? (address.length > 60 ? address.slice(0, 59) + "…" : address)
                    : (over.link.exists ? qsTr("Click to open (%1)") : qsTr("Click to make this page (%1)")).arg(Shortcuts.shown("Ctrl+Enter"))
            }
            contentItem: InkText { id: label; textFormat: Text.PlainText; font.pixelSize: Theme.px(15) }
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 7 }
        }
    }
}
