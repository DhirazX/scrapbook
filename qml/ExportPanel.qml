import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes
import QtCore as Core

// What of a page to export, as what, and where to.
Popup {
    id: panel
    anchors.centerIn: parent
    width: Math.min(470, parent ? parent.width - 32 : 470)
    padding: 26
    topPadding: 20
    bottomPadding: 20
    modal: true
    dim: false
    focus: true
    transformOrigin: Popup.Center
    enter: PopIn {}
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 12 }

    property string notes
    property BoardDocument document: null
    property string pictureFolder
    property bool hasWriting: false
    property bool hasDrawing: false
    property bool file: false // text from elsewhere, which has none either
    property bool day: false // of the journal, which has no whiteboard
    readonly property bool nothing: !hasWriting && !hasDrawing
    readonly property bool done: exporter.result !== ""

    property int what: Exporter.Both
    property int format: Exporter.Pdf
    property bool onPaper: true
    readonly property var formats: what === Exporter.Writing ? [Exporter.Pdf, Exporter.Picture, Exporter.Markdown, Exporter.PlainText]
        : what === Exporter.Both ? [Exporter.Pdf, Exporter.Picture, Exporter.Markdown] : [Exporter.Pdf, Exporter.Picture, Exporter.Svg]
    readonly property bool looks: format !== Exporter.Markdown && format !== Exporter.PlainText // has any
    readonly property string about: {
        const words = what === Exporter.Writing, both = what === Exporter.Both
        switch (format) {
        case Exporter.Pdf: return words ? qsTr("Pages to print or send.") : both ? qsTr("The writing, then the drawing on a page of its own.") : qsTr("The whole drawing on one page.")
        case Exporter.Picture: return both ? qsTr("Side by side in one PNG.") : qsTr("One PNG, to send or post anywhere.")
        case Exporter.Markdown: return both ? qsTr("A folder with the text and the drawing, for Obsidian and the like.") : qsTr("The text just as you typed it, for Obsidian and the like.")
        case Exporter.PlainText: return qsTr("Only the words, without any signs.")
        }
        return qsTr("Stays sharp at any size, for Inkscape, Figma or the web.")
    }

    // `about`: name, notes, document, pictureFolder, what, day.
    function show(subject: var) {
        exporter.forget()
        notes = subject.notes
        document = subject.document
        pictureFolder = subject.pictureFolder
        day = subject.day
        file = subject.file === true
        // A title alone is not writing yet.
        hasWriting = /\n[^]*\S/.test(notes)
        hasDrawing = document !== null && !document.empty
        nameField.text = exporter.fileName(subject.name)
        choose(hasWriting && hasDrawing ? subject.what : hasDrawing ? Exporter.Drawing : Exporter.Writing)
        scroller.contentY = 0
        open()
        go.forceActiveFocus()
    }
    function choose(to: int) {
        what = to
        if (!formats.includes(format))
            format = Exporter.Pdf
    }
    function start() {
        if (done)
            close()
        else if (!nothing && !exporter.busy)
            exporter.start(what, format, onPaper, nameField.text, notes, document, pictureFolder)
    }

    // The folder dialog loads its module on use, as in the settings.
    readonly property string home: localPath(Core.StandardPaths.writableLocation(Core.StandardPaths.HomeLocation))
    function localPath(location: url): string { return decodeURIComponent(location.toString().replace(/^file:\/\//, "")) }
    function toUrl(path: string): url { return "file://" + path.split("/").map(encodeURIComponent).join("/") }
    function shortPath(path: string): string { return path === home || path.startsWith(home + "/") ? "~" + path.slice(home.length) : path }
    property var dialog: null
    function pickFolder() {
        if (!dialog) {
            dialog = Qt.createQmlObject("import QtQuick.Dialogs\nFolderDialog {}", panel.contentItem, "ExportFolder")
            dialog.accepted.connect(() => Settings.exportFolder = panel.localPath(dialog.selectedFolder))
        }
        dialog.currentFolder = toUrl(Settings.exportFolder)
        dialog.open()
    }

    Exporter {
        id: exporter
        onBusyChanged: scroller.contentY = Math.max(0, scroller.contentHeight - scroller.height) // to how it went
        palette: Theme.lightBoardColors
        paper: Theme.lightPaper
        rule: Settings.paperStyle === Settings.Plain ? "transparent" : Theme.lightRule
        faint: Theme.lightFaint
        accent: Theme.lightAccent
        family: Theme.family
        drawingFamily: Theme.drawingFamily
        textSize: Theme.ownFont || Settings.writingFont === Settings.NerdFont ? 20 : 22
    }

    component Label: InkText { font.pixelSize: Theme.px(16); color: Theme.faint }

    // Words next to each other of which one is picked, with a pen stroke under it.
    component Choices: Row {
        id: choices
        property var model // [value, word, possible]
        property int picked
        signal chosen(int value)
        spacing: 20
        Repeater {
            model: choices.model
            AbstractButton {
                id: choice
                required property var modelData
                readonly property bool on: choices.picked === modelData[0]
                enabled: modelData[2] && !panel.done && !exporter.busy
                opacity: modelData[2] ? 1 : 0.45
                text: modelData[1]
                topPadding: 2
                bottomPadding: 7
                focusPolicy: Qt.TabFocus
                Accessible.role: Accessible.RadioButton
                Accessible.name: text
                Accessible.checkable: true
                Accessible.checked: on
                onClicked: choices.chosen(modelData[0])
                HoverHandler { cursorShape: Qt.PointingHandCursor }
                contentItem: InkText {
                    text: choice.text
                    font.pixelSize: Theme.px(21)
                    color: choice.on ? Theme.ink : choice.hovered || choice.visualFocus ? Theme.accent : Theme.faint
                    Behavior on color { ColorAnimation { duration: 150 } }
                }
                Shape {
                    y: choice.height - 6
                    preferredRendererType: Shape.CurveRenderer
                    opacity: choice.on ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: 150 } }
                    ShapePath {
                        strokeColor: Theme.accent
                        strokeWidth: 2.2
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        startX: 0; startY: 2.2
                        PathCubic { control1X: choice.width * 0.3; control1Y: -0.6; control2X: choice.width * 0.62; control2Y: 3.6; x: choice.width; y: 0.8 }
                    }
                }
            }
        }
    }

    height: Math.min(implicitHeight, parent ? parent.height - 24 : implicitHeight)
    contentItem: Flickable { // moves only where the window is too low for all of it
        id: scroller
        implicitHeight: content.implicitHeight
        contentHeight: content.implicitHeight
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        clip: interactive
        ScrollBar.vertical: ScrollBar { policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        SmoothScroll { flick: scroller; bar: scroller.ScrollBar.vertical }

        Column {
            id: content
            width: scroller.width
            spacing: 6
            Keys.onReturnPressed: panel.start()
            Keys.onEnterPressed: panel.start()

            InkText { text: panel.day ? qsTr("export this day") : panel.file ? qsTr("export this text") : qsTr("export this page"); font.pixelSize: Theme.px(25); color: Theme.accent; bottomPadding: 6 }

            InkText {
                visible: panel.nothing
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("There is nothing here yet. Write or draw something first.")
                font.pixelSize: Theme.px(19)
                bottomPadding: 10
            }

            Column {
                visible: !panel.nothing
                width: parent.width
                spacing: 6

                Label { visible: !panel.day && !panel.file; text: qsTr("what") }
                Choices {
                    visible: !panel.day && !panel.file
                    model: [[Exporter.Writing, qsTr("writing"), panel.hasWriting], [Exporter.Both, qsTr("both"), panel.hasWriting && panel.hasDrawing], [Exporter.Drawing, qsTr("whiteboard"), panel.hasDrawing]]
                    picked: panel.what
                    onChosen: value => panel.choose(value)
                    bottomPadding: 8
                }

                Label { text: qsTr("as") }
                Choices {
                    readonly property var names: ({ [Exporter.Pdf]: qsTr("PDF"), [Exporter.Picture]: qsTr("picture"), [Exporter.Markdown]: qsTr("Markdown"), [Exporter.PlainText]: qsTr("plain text"), [Exporter.Svg]: qsTr("SVG") })
                    model: panel.formats.map(f => [f, names[f], true])
                    picked: panel.format
                    onChosen: value => panel.format = value
                }
                Label { width: parent.width; wrapMode: Text.Wrap; text: panel.about; bottomPadding: 8 }

                // Keeps its room, so that nothing jumps.
                AbstractButton {
                    id: paperBox
                    enabled: panel.looks && !panel.done && !exporter.busy
                    opacity: panel.looks ? 1 : 0
                    focusPolicy: Qt.TabFocus
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("on paper")
                    Accessible.checkable: true
                    Accessible.checked: panel.onPaper
                    onClicked: panel.onPaper = !panel.onPaper
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                    contentItem: Row {
                        spacing: 10
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 18; height: 18; radius: 4
                            color: "transparent"
                            border { width: 1.6; color: panel.onPaper || paperBox.visualFocus || paperBox.hovered ? Theme.accent : Theme.faint }
                            Shape {
                                visible: panel.onPaper
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath { strokeColor: Theme.accent; strokeWidth: 2.2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: "M4 9.4L8 13.4L17 1" } }
                            }
                        }
                        InkText { anchors.verticalCenter: parent.verticalCenter; text: qsTr("on paper"); font.pixelSize: Theme.px(19) }
                        Label { anchors.verticalCenter: parent.verticalCenter; text: panel.onPaper ? "" : panel.format === Exporter.Pdf ? qsTr("plain white") : qsTr("see-through") }
                    }
                }

                Label { text: qsTr("name"); topPadding: 8 }
                Item {
                    width: parent.width
                    height: nameField.height
                    TextField {
                        id: nameField
                        width: parent.width
                        padding: 6
                        leftPadding: 10
                        rightPadding: endingText.width + 14
                        font { family: Theme.family; pixelSize: Theme.px(19) }
                        color: Theme.ink
                        selectionColor: Theme.selection
                        selectedTextColor: Theme.ink
                        maximumLength: 120
                        readOnly: panel.done || exporter.busy
                        Accessible.name: qsTr("Name of the file")
                        background: Rectangle { radius: 7; color: Theme.paper; border.color: nameField.activeFocus ? Theme.accent : Theme.rule }
                    }
                    Label {
                        id: endingText
                        anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
                        text: exporter.ending(panel.what, panel.format) || qsTr("folder")
                    }
                }
                Item {
                    width: parent.width
                    height: change.height
                    Label {
                        anchors { left: parent.left; right: change.left; rightMargin: 8; verticalCenter: parent.verticalCenter }
                        text: qsTr("in %1").arg(panel.shortPath(Settings.exportFolder))
                        textFormat: Text.PlainText
                        elide: Text.ElideMiddle
                    }
                    TextButton {
                        id: change
                        anchors { right: parent.right; rightMargin: -6 }
                        enabled: !panel.done && !exporter.busy
                        text: qsTr("change")
                        font.pixelSize: Theme.px(17)
                        Accessible.name: qsTr("Change the folder for exports")
                        onClicked: panel.pickFolder()
                    }
                }
            }

            // How it went, always with the same room.
            InkText {
                width: parent.width
                height: Math.max(implicitHeight, Theme.px(24))
                visible: !panel.nothing
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                maximumLineCount: 3
                elide: Text.ElideRight
                font.pixelSize: Theme.px(17)
                color: exporter.problem !== "" ? Theme.accent : Theme.ink
                text: exporter.busy ? qsTr("exporting…") : exporter.problem !== "" ? exporter.problem
                    : panel.done ? qsTr("Done: %1").arg(exporter.result.split("/").pop()) : ""
            }

            Row {
                anchors.right: parent.right
                anchors.rightMargin: -6
                spacing: 14
                TextButton { visible: panel.done; text: qsTr("show folder"); font.pixelSize: Theme.px(20); onClicked: Qt.openUrlExternally(panel.toUrl(Settings.exportFolder)) }
                TextButton { visible: panel.done; text: qsTr("open"); font.pixelSize: Theme.px(20); onClicked: Qt.openUrlExternally(panel.toUrl(exporter.result)) }
                TextButton { visible: !panel.done; text: panel.nothing ? qsTr("okay") : qsTr("cancel"); font.pixelSize: Theme.px(20); onClicked: panel.close() }
                TextButton {
                    id: go
                    visible: !panel.nothing
                    enabled: !exporter.busy
                    highlighted: true
                    text: panel.done ? qsTr("okay") : qsTr("export")
                    font.pixelSize: Theme.px(20)
                    onClicked: panel.start()
                }
            }
        }
    }
}
