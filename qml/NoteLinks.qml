import QtQuick
import QtQuick.Controls.Basic

// Links between pages, laid over the text they are in: following, picking and dropping
// them, and below the text the pages that link here.
Item {
    id: links
    required property TextEdit editor
    required property BoardLibrary library
    required property Flickable scroller // what the text scrolls in
    readonly property MarkdownEditor markdown: library.notes
    readonly property real bottomEdge: from.visible ? from.y + from.height + Theme.lineHeight : 0
    signal linkWanted(string text)
    signal pageWanted(string id)

    // The link whose name is really under this point, not just the nearest one.
    function linkUnder(x: real, y: real): var {
        const at = editor.positionAt(x, y)
        const link = markdown.linkAt(at)
        if (link.text === undefined || at < link.start + 2 || at > link.end - 2)
            return null
        const r = editor.positionToRectangle(at)
        const off = x - r.x
        const near = y >= r.y && y <= r.y + r.height && Math.abs(off) <= Theme.writingSize
        return near && !(at === link.start + 2 && off < 0) && !(at === link.end - 2 && off > 0) ? link : null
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
        id: tap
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
                Qt.callLater(links.linkWanted, link.text) // once the editor is done with the click
        }
    }

    Connections {
        target: links.markdown
        function onLinkFollowed(text) { Qt.callLater(links.linkWanted, text) }
        function onLinkingChanged() {
            if (links.markdown.linking)
                picker.active = true
            if (picker.item && picker.item.visible !== links.markdown.linking) {
                if (links.markdown.linking)
                    picker.item.open()
                else
                    picker.item.close()
            }
        }
    }
    Connections { target: links.editor; function onActiveFocusChanged() { if (!links.editor.activeFocus) links.markdown.endLinking() } }
    Loader {
        id: picker
        active: false
        sourceComponent: LinkPicker { editor: links.editor; library: links.library; scroller: links.scroller }
    }

    // Made when first needed, to keep startup fast.
    Loader {
        id: hint
        active: false
        readonly property bool wanted: over.link !== null
        onWantedChanged: if (wanted) active = true
        sourceComponent: ToolTip {
            parent: links
            visible: hint.wanted
            delay: 600
            padding: 6
            horizontalPadding: 10
            onAboutToShow: {
                if (!over.link)
                    return
                const r = links.editor.positionToRectangle(over.link.start)
                x = r.x
                y = r.y + r.height + 4
                label.text = over.link.exists ? qsTr("Click to open (Ctrl+Enter)") : qsTr("Click to make this page (Ctrl+Enter)")
            }
            contentItem: InkText { id: label; font.pixelSize: Theme.px(15) }
            background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 7 }
        }
    }

    // A page dragged here, from the list of pages, becomes a link to it.
    DropArea {
        id: drop
        anchors.fill: parent
        keys: ["application/x-scrapbook-page"]
        property int spot: -1
        function aim(x: real, y: real) { spot = links.editor.positionAt(x, y) }
        onEntered: drag => aim(drag.x, drag.y)
        onPositionChanged: drag => aim(drag.x, drag.y)
        onExited: spot = -1
        onDropped: event => {
            aim(event.x, event.y)
            const id = event.getDataAsString("application/x-scrapbook-page") || event.source?.boardId || ""
            const taken = !links.editor.readOnly && links.library.insertLink(id, spot)
            spot = -1
            event.accepted = taken
            if (taken)
                links.editor.forceActiveFocus()
        }
        Rectangle {
            readonly property rect at: drop.spot >= 0 ? links.editor.positionToRectangle(drop.spot) : Qt.rect(0, 0, 0, 0)
            visible: drop.spot >= 0
            x: at.x - 1
            y: at.y
            width: 3
            height: at.height
            radius: 1.5
            color: Theme.accent
        }
    }

    // At the foot of the paper, or under the text once that reaches down there; on the
    // paper's lines, as if written there.
    component FootText: TextButton {
        height: Theme.lineHeight
        padding: 0
        topPadding: height - implicitContentHeight - from.belowText
        focusPolicy: Qt.NoFocus
        font.pixelSize: Theme.px(16)
    }
    FontMetrics { id: metrics; font { family: Theme.family; pixelSize: Theme.px(16) } }
    Flow {
        id: from
        readonly property int most: 8
        readonly property int belowText: Math.round(Theme.lineHeight / 5 - metrics.descent) // like the text above
        property string allFor // the page for which every name is shown
        readonly property bool all: allFor === links.library.boardId
        readonly property var pages: links.library.linkedFrom
        readonly property real foot: links.scroller.height - height - 20
        visible: pages.length > 0 && links.library.editable
        width: parent.width
        y: Math.max(links.editor.implicitHeight + Theme.lineHeight, Math.floor(foot / Theme.lineHeight) * Theme.lineHeight)
        spacing: 0
        InkText {
            height: Theme.lineHeight
            rightPadding: 12
            topPadding: height - contentHeight - from.belowText
            text: qsTr("linked from")
            color: Theme.marker
            font.pixelSize: Theme.px(16)
        }
        Repeater {
            model: from.all ? from.pages : from.pages.slice(0, from.most)
            FootText {
                required property var modelData
                text: modelData.name
                width: Math.min(implicitWidth, from.width)
                rightPadding: 16
                onClicked: links.pageWanted(modelData.id)
            }
        }
        FootText {
            visible: !from.all && from.pages.length > from.most
            text: qsTr("and %1 more…").arg(from.pages.length - from.most)
            onClicked: from.allFor = links.library.boardId
        }
    }
}
