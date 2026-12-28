import QtQuick
import QtQuick.Controls.Basic

// The pages to choose from while a [[link]] is being typed. The keyboard stays with the
// text; MarkdownEditor passes on the few keys that are meant for this list.
Popup {
    id: picker
    required property TextEdit editor
    required property BoardLibrary library
    readonly property MarkdownEditor markdown: library.notes
    property Flickable scroller: null // what the text scrolls in

    readonly property var targets: visible ? library.linkTargets(markdown.linkQuery) : []
    onTargetsChanged: { list.currentIndex = targets.length > 0 ? 0 : -1; list.positionViewAtBeginning(); Qt.callLater(place) }
    Binding { target: picker.markdown; property: "linkChoices"; value: picker.visible && picker.targets.length > 0 }

    function pick(index: int) {
        const target = targets[index]
        if (!target)
            return
        if (target.id !== "")
            library.linkTo(target.id)
        else
            library.linkToNew(target.name)
    }
    Connections {
        target: picker.markdown
        function onLinkMoved(step) { list.currentIndex = (list.currentIndex + step + list.count) % list.count }
        function onLinkChosen() { picker.pick(list.currentIndex) }
    }

    // Under the line being written, or above it when there is no room below.
    function place() {
        if (!markdown.linking)
            return
        const line = editor.cursorRectangle
        const top = editor.mapToItem(null, 0, line.y).y
        x = editor.positionToRectangle(markdown.linkStart).x - 22
        y = top + line.height + 4 + height > editor.Window.height - margins ? line.y - height - 4 : line.y + line.height + 4
    }
    onAboutToShow: place()
    onHeightChanged: place()
    Connections { target: picker.scroller; function onContentYChanged() { picker.place() } }

    parent: editor
    margins: 8
    width: 320
    padding: 6
    focus: false
    closePolicy: Popup.NoAutoClose
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }

    contentItem: Column {
        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, 6 * 36)
            visible: count > 0
            clip: true
            model: picker.targets
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar { policy: list.contentHeight > list.height ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
            SmoothScroll { flick: list; bar: list.ScrollBar.vertical }

            delegate: AbstractButton {
                id: row
                required property int index
                required property var modelData
                readonly property bool fresh: modelData.id === ""
                width: ListView.view.width
                height: 36
                focusPolicy: Qt.NoFocus
                Accessible.name: fresh ? qsTr("New page %1").arg(modelData.name) : modelData.name
                onClicked: picker.pick(index)
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle {
                    radius: 7
                    color: row.ListView.isCurrentItem ? Theme.selection : row.hovered ? Theme.paper : Qt.alpha(Theme.paper, 0)
                    Behavior on color { ColorAnimation { duration: 110 } }
                }
                contentItem: Item {
                    SketchIcon {
                        id: kind
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        name: row.fresh ? "plus" : "page"
                        color: row.ListView.isCurrentItem ? Theme.ink : Theme.faint
                        size: 18
                    }
                    InkText {
                        anchors { left: kind.right; leftMargin: 9; right: when.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: row.fresh ? qsTr("new page “%1”").arg(row.modelData.name) : row.modelData.name
                        elide: Text.ElideRight
                        font.pixelSize: Theme.px(17)
                    }
                    InkText {
                        id: when
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: row.modelData.when
                        color: Theme.faint
                        font.pixelSize: Theme.px(14)
                    }
                }
            }
        }
        InkText {
            visible: list.count === 0
            width: parent.width
            padding: 8
            text: qsTr("Type a name to link to a new page.")
            wrapMode: Text.Wrap
            color: Theme.faint
            font.pixelSize: Theme.px(15)
        }
    }
}
