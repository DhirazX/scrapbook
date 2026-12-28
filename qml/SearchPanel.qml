import QtQuick
import QtQuick.Controls.Basic

// Search over everything, from anywhere. Nothing behind it changes until a result is picked.
Popup {
    id: panel
    property string openPage: ""
    signal pagePicked(string id, int position, int length)
    signal dayPicked(string day, int position, int length)

    width: Math.min(620, parent ? parent.width - 32 : 620)
    x: parent ? (parent.width - width) / 2 : 0
    y: parent ? Math.max(16, parent.height * 0.14) : 0
    padding: 14
    focus: true
    transformOrigin: Popup.Top
    enter: PopIn {}
    modal: true
    Overlay.modal: Rectangle { color: Qt.alpha(Theme.dark ? "#000000" : Theme.ink, Theme.dark ? 0.35 : 0.12) }
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 14 }

    onAboutToShow: { field.text = ""; results.openPage = openPage; results.refresh() }
    onClosed: field.openFirst = false

    SearchModel { id: results; query: field.text }

    contentItem: Column {
        spacing: 8

        Row {
            width: parent.width
            spacing: 10
            SketchIcon { id: glass; anchors.verticalCenter: parent.verticalCenter; name: "search"; size: 24 }
            TextField {
                id: field
                focus: true // has the keyboard at once, even while the popup is still appearing
                width: parent.width - glass.width - parent.spacing
                padding: 6
                placeholderText: qsTr("Search pages and journal")
                placeholderTextColor: Theme.faint
                color: Theme.ink
                selectionColor: Theme.selection
                selectedTextColor: Theme.ink
                font { family: Theme.family; pixelSize: Theme.px(24) }
                background: null
                Keys.onDownPressed: list.incrementCurrentIndex()
                Keys.onUpPressed: list.decrementCurrentIndex()
                // Return pressed before the results are in opens the first one when they arrive.
                property bool openFirst: false
                onTextEdited: openFirst = false
                onAccepted: if (results.busy) openFirst = true; else list.openCurrent()
            }
        }

        Rectangle { width: parent.width; height: 1; color: Theme.rule; visible: list.count > 0 || nothing.visible }

        InkText {
            visible: field.text.trim() === "" && list.count > 0
            leftPadding: 10
            text: qsTr("lately")
            color: Theme.faint
            font.pixelSize: Theme.px(15)
        }

        ListView {
            id: list
            width: parent.width
            height: Math.min(contentHeight, panel.parent ? panel.parent.height * 0.8 - panel.y - 90 : 400)
            visible: count > 0
            clip: true
            model: results
            boundsBehavior: Flickable.StopAtBounds
            highlightMoveDuration: 0
            ScrollBar.vertical: ScrollBar {}
            SmoothScroll { flick: list; bar: list.ScrollBar.vertical }
            Connections {
                target: results
                function onBusyChanged() {
                    if (results.busy)
                        return
                    list.currentIndex = results.count > 0 ? 0 : -1
                    if (field.openFirst)
                        Qt.callLater(list.openFirst) // once the list has made its rows
                }
            }
            function openFirst() {
                if (!field.openFirst)
                    return // typed on or closed in the meantime
                field.openFirst = false
                forceLayout()
                openCurrent()
            }
            function openCurrent() { if (currentItem) currentItem.clicked() }

            delegate: AbstractButton {
                id: row
                required property int index
                required property bool isPage
                required property string target
                required property string title
                required property string when
                required property string snippet
                required property int position
                required property int matchLength
                readonly property color quiet: ListView.isCurrentItem ? Qt.alpha(Theme.ink, 0.75) : Theme.faint
                width: ListView.view.width
                height: snippet !== "" ? 58 : 42
                focusPolicy: Qt.NoFocus
                Accessible.name: title
                onClicked: {
                    panel.close()
                    if (isPage)
                        panel.pagePicked(target, position, matchLength)
                    else
                        panel.dayPicked(target, position, matchLength)
                }
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                background: Rectangle {
                    radius: 9
                    color: row.ListView.isCurrentItem ? Theme.selection : row.hovered ? Theme.paper : Qt.alpha(Theme.paper, 0)
                    Behavior on color { ColorAnimation { duration: 110 } }
                }
                contentItem: Item {
                    SketchIcon {
                        id: kind
                        x: 10
                        anchors.verticalCenter: parent.verticalCenter
                        name: row.isPage ? "page" : "book"
                        color: row.quiet
                        size: 22
                    }
                    InkText {
                        id: age
                        anchors { right: parent.right; rightMargin: 12; baseline: heading.baseline }
                        text: row.when
                        color: row.quiet
                        font.pixelSize: Theme.px(15)
                    }
                    InkText {
                        id: heading
                        anchors { left: kind.right; leftMargin: 12; right: age.left; rightMargin: 10 }
                        y: row.snippet !== "" ? 7 : (parent.height - height) / 2
                        text: row.title
                        elide: Text.ElideRight
                        font.pixelSize: Theme.px(19)
                    }
                    InkText {
                        anchors { left: heading.left; right: parent.right; rightMargin: 12; top: heading.bottom }
                        visible: row.snippet !== ""
                        text: row.snippet
                        textFormat: Text.StyledText
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        color: row.quiet
                        font.pixelSize: Theme.px(16)
                    }
                }
            }
        }

        InkText {
            id: nothing
            visible: field.text.trim() !== "" && !results.busy && results.count === 0
            leftPadding: 10
            bottomPadding: 6
            text: qsTr("Nothing found")
            color: Theme.faint
            font.pixelSize: Theme.px(18)
        }
    }
}
