import QtQuick
import QtQuick.Controls.Basic

// Links between pages, laid over the text they are in: picking and dropping them,
// and below the text the pages that link here.
Item {
    id: links
    required property TextEdit editor
    required property BoardLibrary library
    required property Flickable scroller // what the text scrolls in
    readonly property MarkdownEditor markdown: library.notes
    readonly property real bottomEdge: from.visible ? from.y + from.height + Theme.lineHeight : 0
    signal pageWanted(string id)

    Connections {
        target: links.markdown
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
