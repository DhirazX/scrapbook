import QtCore as Core // it has a Settings type of its own
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

// A page of its own, beside the sidebar.
// Appearance changes apply at once. Folder changes are only requested, because the
// owner has to save the open entry before entries are copied.
FocusScope {
    id: panel

    // An empty url means "use the default folder".
    signal journalFolderPicked(url folder)
    signal boardsFolderPicked(url folder)
    signal shortcutsWanted()

    // The outcome of the last folder change, set by the owner; cleared when shown again.
    property string folderMessage
    property bool folderMessageIsError: false
    property string configMessage

    readonly property string home: localPath(Core.StandardPaths.writableLocation(Core.StandardPaths.HomeLocation))

    function localPath(location: url): string {
        return decodeURIComponent(location.toString().replace(/^file:\/\//, ""))
    }
    function toUrl(path: string): url {
        return "file://" + path.split("/").map(encodeURIComponent).join("/")
    }
    function shortPath(path: string): string {
        return path === home || path.startsWith(home + "/") ? "~" + path.slice(home.length) : path
    }

    // Rarely needed, so its module loads on use, not at startup.
    property var dialog: null
    function pickFolder(current: string, done: var) {
        if (dialog)
            dialog.destroy()
        dialog = Qt.createQmlObject("import QtQuick.Dialogs\nFolderDialog {}", panel, "FolderPicker")
        dialog.currentFolder = toUrl(current)
        dialog.accepted.connect(() => done(dialog.selectedFolder))
        dialog.open()
    }
    // QML cannot tell whether a folder exists, so the owner may supply this. The default
    // folders only appear once something is saved; a missing one is not opened.
    property var folderExists: path => true
    function openFolder(path: string) {
        if (folderExists(path))
            Qt.openUrlExternally(toUrl(path))
    }

    function show() {
        folderMessage = ""
        folderMessageIsError = false
        configMessage = ""
        scroller.contentY = 0
        forceActiveFocus()
    }

    Rectangle { anchors.fill: parent; color: Theme.paper }

    component FocusRing: Rectangle {
        anchors { fill: parent; margins: -3 }
        radius: 8
        color: "transparent"
        border.color: Theme.faint
        visible: parent.visualFocus
    }

    component Tip: ToolTip {
        id: tip
        visible: parent.hovered && text !== ""
        delay: 600
        contentItem: InkText { text: tip.text; textFormat: Text.PlainText; font.pixelSize: Theme.px(16); wrapMode: Text.WrapAnywhere }
        background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 6 }
    }

    component Choice: AbstractButton {
        id: choice
        property bool active: false
        property string name
        property string tip: name
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checkable: true
        Accessible.checked: active
        focusPolicy: Qt.TabFocus
        Tip { text: choice.tip }
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        FocusRing {}
    }

    component Word: Choice {
        id: word
        tip: ""
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        contentItem: InkText {
            text: word.name
            font.pixelSize: Theme.px(20)
            color: word.active ? Theme.accent : word.hovered ? Theme.ink : Theme.faint
            Behavior on color { ColorAnimation { duration: 150 } }
        }
    }

    component Heading: InkText {
        topPadding: 30
        bottomPadding: 8
        font.pixelSize: Theme.px(26)
    }

    component Line: Rectangle { width: parent.width; height: 1; color: Theme.rule }

    component Setting: Item {
        property string label
        property string setting // its name in Settings
        property bool fixed: Settings.fixed.includes(setting)
        default property alias choices: choiceRow.data
        width: parent.width
        height: 62
        Column {
            anchors.verticalCenter: parent.verticalCenter
            InkText {
                text: parent.parent.label
                color: Theme.faint
                font.pixelSize: Theme.px(19)
            }
            InkText { // why nothing here can be chosen
                visible: parent.parent.fixed
                text: qsTr("from config.toml")
                color: Theme.accent
                font.pixelSize: Theme.px(14)
            }
        }
        Row {
            id: choiceRow
            x: 130
            height: parent.height
            enabled: !parent.fixed
            opacity: enabled ? 1 : 0.5
            spacing: 24
        }
    }

    component Folder: Item {
        id: folder
        property string label
        property string path
        property bool isDefault: true
        signal picked(url folder)
        width: parent.width
        height: 76
        InkText {
            text: folder.label
            color: Theme.faint
            font.pixelSize: Theme.px(18)
            y: 12
        }
        Row {
            anchors.right: parent.right
            anchors.rightMargin: -6
            y: 6
            TextButton {
                visible: !folder.isDefault
                text: qsTr("reset")
                font.pixelSize: Theme.px(18)
                padding: 5
                Accessible.name: qsTr("Use the default %1 folder").arg(folder.label)
                onClicked: folder.picked("")
                FocusRing { anchors.margins: 1 }
            }
            TextButton {
                text: qsTr("change")
                font.pixelSize: Theme.px(18)
                padding: 5
                highlighted: true
                Accessible.name: qsTr("Change the %1 folder").arg(folder.label)
                onClicked: panel.pickFolder(folder.path, url => folder.picked(url))
                FocusRing { anchors.margins: 1 }
            }
        }
        AbstractButton {
            id: pathButton
            y: 40
            width: Math.min(implicitWidth, parent.width)
            focusPolicy: Qt.TabFocus
            Accessible.name: qsTr("Open %1").arg(folder.path)
            onClicked: panel.openFolder(folder.path)
            contentItem: InkText {
                text: panel.shortPath(folder.path)
                textFormat: Text.PlainText
                elide: Text.ElideMiddle
                font.pixelSize: Theme.px(18)
                font.underline: pathButton.hovered
            }
            Tip { text: folder.path }
            HoverHandler { cursorShape: Qt.PointingHandCursor }
            FocusRing {}
        }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: column.implicitHeight + 48
        boundsBehavior: Flickable.StopAtBounds
        interactive: contentHeight > height
        clip: interactive
        ScrollBar.vertical: ScrollBar { policy: scroller.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff }
        SmoothScroll { flick: scroller; bar: scroller.ScrollBar.vertical }

        // Tabbing must not leave the focused control out of sight.
        readonly property Item focused: panel.visible && panel.Window.window ? panel.Window.window.activeFocusItem : null
        onFocusedChanged: {
            let item = focused
            while (item && item !== column)
                item = item.parent
            if (!item || focused === column)
                return
            const top = focused.mapToItem(column, 0, 0).y - 8
            const bottom = top + focused.height + 16
            if (top < contentY)
                contentY = Math.max(0, top)
            else if (bottom > contentY + height)
                contentY = Math.min(contentHeight - height, bottom - height)
        }

        Column {
            id: column
            anchors.horizontalCenter: parent.horizontalCenter
            width: Math.min(600, scroller.width - 64)

            // Space already works; Return should too.
            function press(event) {
                if (scroller.focused instanceof AbstractButton && !event.isAutoRepeat)
                    scroller.focused.click()
            }
            Keys.onReturnPressed: event => press(event)
            Keys.onEnterPressed: event => press(event)

            Heading { text: qsTr("look") }
            Line {}
            Setting {
                label: qsTr("colours")
                setting: "colorMode"
                Repeater {
                    model: [qsTr("light"), qsTr("dark"), qsTr("system")]
                    Word {
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.colorMode === index
                        onClicked: Settings.colorMode = index
                    }
                }
            }

            Line {}
            Setting {
                label: qsTr("paper")
                setting: "paperStyle"
                Repeater {
                    model: [qsTr("ruled"), qsTr("dotted"), qsTr("grid"), qsTr("plain")]
                    Choice {
                        id: sheet
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.paperStyle === index
                        width: 40; height: 30
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Settings.paperStyle = index
                        background: Rectangle {
                            radius: 5
                            color: Theme.paper
                            border.width: sheet.active ? 2 : 1
                            border.color: sheet.active ? Theme.accent : sheet.hovered ? Theme.faint : Theme.rule
                            Behavior on border.color { ColorAnimation { duration: 150 } }
                        }
                        contentItem: Item {
                            readonly property color pencil: Theme.marker
                            Repeater { // across
                                model: sheet.index === Settings.Ruled || sheet.index === Settings.Grid ? 3 : 0
                                Rectangle {
                                    required property int index
                                    x: 5; y: 7 + index * 8
                                    width: 30; height: 1
                                    color: parent.pencil
                                }
                            }
                            Repeater { // down
                                model: sheet.index === Settings.Grid ? 4 : 0
                                Rectangle {
                                    required property int index
                                    x: 8 + index * 8; y: 4
                                    width: 1; height: 22
                                    color: parent.pencil
                                }
                            }
                            Repeater {
                                model: sheet.index === Settings.Dotted ? 12 : 0
                                Rectangle {
                                    required property int index
                                    x: 7 + (index % 4) * 8; y: 6 + Math.floor(index / 4) * 8
                                    width: 2; height: 2; radius: 1
                                    color: parent.pencil
                                }
                            }
                        }
                    }
                }
            }

            Line {}
            Setting {
                label: qsTr("font")
                setting: "writingFont"
                height: 124
                Repeater {
                    model: [qsTr("handwriting"), qsTr("serif"), qsTr("nerd")]
                    Choice {
                        id: face
                        required property int index
                        required property string modelData
                        name: modelData
                        tip: ""
                        active: Settings.writingFont === index && !Theme.ownFont
                        width: 126; height: 96
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Settings.writingFont = index
                        background: Rectangle {
                            radius: 10
                            color: Theme.card
                            border.width: face.active ? 2 : 1
                            border.color: face.active ? Theme.accent : face.hovered ? Theme.faint : Theme.rule
                            Behavior on border.color { ColorAnimation { duration: 150 } }
                        }
                        // Each in its own font, on shared baselines.
                        contentItem: Item {
                            InkText {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 50 - baselineOffset
                                text: "Aa"
                                font { family: Fonts.preview(face.index); pixelSize: [38, 38, 34][face.index] }
                            }
                            InkText {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 80 - baselineOffset
                                text: face.name
                                font { family: Fonts.preview(face.index); pixelSize: [17, 17, 15][face.index] }
                                color: face.active ? Theme.accent : face.hovered ? Theme.ink : Theme.faint
                                Behavior on color { ColorAnimation { duration: 150 } }
                            }
                        }
                    }
                }
            }
            Line {}

            Setting {
                label: qsTr("text size")
                setting: "textSize"
                Repeater {
                    model: [qsTr("small"), qsTr("medium"), qsTr("large")]
                    Choice {
                        id: letter
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.textSize === index && Settings.customSize === 0
                        width: 24; height: 34
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Settings.textSize = index
                        // A shared baseline, so they read as one letter growing.
                        contentItem: Item {
                            InkText {
                                anchors.horizontalCenter: parent.horizontalCenter
                                y: 23 - baselineOffset
                                text: "a"
                                font.pixelSize: [17, 23, 30][letter.index]
                                color: letter.active ? Theme.accent : letter.hovered ? Theme.ink : Theme.faint
                                Behavior on color { ColorAnimation { duration: 150 } }
                            }
                        }
                    }
                }
            }

            Line {}
            Setting {
                label: qsTr("width")
                setting: "writingWidth"
                Repeater {
                    model: [qsTr("normal"), qsTr("wide"), qsTr("full")]
                    Choice {
                        id: breadth
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.writingWidth === index && Settings.customWidth === 0
                        width: 54; height: 34
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Settings.writingWidth = index
                        background: Rectangle {
                            radius: 5
                            color: Theme.paper
                            border.width: breadth.active ? 2 : 1
                            border.color: breadth.active ? Theme.accent : breadth.hovered ? Theme.faint : Theme.rule
                            Behavior on border.color { ColorAnimation { duration: 150 } }
                        }
                        contentItem: Item { // a few lines of writing, as wide as they would be
                            Repeater {
                                model: 4
                                Rectangle {
                                    required property int index
                                    readonly property int room: [20, 32, 46][breadth.index]
                                    x: (54 - room) / 2; y: 8 + index * 6
                                    width: index === 3 ? room * 0.6 : room
                                    height: 1
                                    color: breadth.active ? Theme.accent : Theme.marker
                                }
                            }
                        }
                    }
                }
            }

            Line {}
            Setting {
                label: qsTr("accent")
                setting: "accent"
                fixed: Theme.ownAccent || Settings.fixed.includes("accent")
                Repeater {
                    model: [qsTr("rust"), qsTr("moss"), qsTr("ocean"), qsTr("plum")]
                    Choice {
                        id: dot
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.accent === index && !Theme.ownAccent
                        width: 28; height: 28
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: Settings.accent = index
                        contentItem: Item {
                            Rectangle {
                                anchors.centerIn: parent
                                width: dot.hovered && !dot.active ? 18 : 16
                                Behavior on width { NumberAnimation { duration: 120 } }
                                height: width; radius: width / 2
                                color: Theme.accentOf(dot.index)
                            }
                            // One loose pen stroke that overshoots where it began.
                            Shape {
                                visible: dot.active
                                width: 28; height: 28
                                rotation: dot.index * 70
                                preferredRendererType: Shape.CurveRenderer
                                ShapePath {
                                    strokeColor: Theme.accentOf(dot.index)
                                    strokeWidth: 1.6
                                    fillColor: "transparent"
                                    capStyle: ShapePath.RoundCap
                                    PathSvg { path: "M 17.5 2.2 C 9 0.4 1.6 6 1.9 14.2 C 2.2 22 8.6 26.6 15 26 C 22.4 25.3 26.6 19.6 25.9 12.8 C 25.2 6.4 19.6 2.6 12.6 3.4" }
                                }
                            }
                        }
                    }
                }
            }

            Line {}
            Setting {
                label: qsTr("opens on")
                setting: "startOn"
                Repeater {
                    model: [qsTr("last page"), qsTr("journal"), qsTr("new page")]
                    Word {
                        required property int index
                        required property string modelData
                        name: modelData
                        active: Settings.startOn === index
                        onClicked: Settings.startOn = index
                    }
                }
            }

            Line {}

            Heading { text: qsTr("folders") }
            Line {}
            Folder {
                label: qsTr("journal")
                path: Settings.journalFolder
                isDefault: Settings.journalFolderIsDefault
                onPicked: url => panel.journalFolderPicked(url)
            }
            Line {}
            Folder {
                label: qsTr("pages")
                path: Settings.boardsFolder
                isDefault: Settings.boardsFolderIsDefault
                onPicked: url => panel.boardsFolderPicked(url)
            }

            Line {}
            InkText {
                width: parent.width
                topPadding: 12
                bottomPadding: 20
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pixelSize: Theme.px(16)
                color: panel.folderMessage === "" ? Theme.faint : panel.folderMessageIsError ? Theme.accentOf(Settings.Rust) : Theme.ink
                text: panel.folderMessage !== "" ? panel.folderMessage
                    : qsTr("Changing a folder copies what's in it and leaves the old one alone.")
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }

            Heading { text: qsTr("config file"); topPadding: 6 }
            Line {}
            InkText {
                width: parent.width
                topPadding: 12
                bottomPadding: 6
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                font.pixelSize: Theme.px(16)
                readonly property string problem: panel.configMessage || Settings.configProblem
                color: problem !== "" ? Theme.accentOf(Settings.Rust) : Theme.faint
                text: problem !== "" ? problem
                    : Settings.hasConfig ? qsTr("What it says wins over this page. Changes show as soon as you save it.")
                    : qsTr("For any font, your own colours and your own keys. Everything you can set is listed in it.")
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }
            TextButton {
                x: -6
                width: Math.min(implicitWidth, parent.width + 12)
                text: Settings.hasConfig ? qsTr("open %1").arg(panel.shortPath(Settings.configFile)) : qsTr("make a config file")
                font.pixelSize: Theme.px(18)
                highlighted: true
                onClicked: {
                    panel.configMessage = Settings.hasConfig ? "" : Settings.createConfig()
                    if (panel.configMessage === "" && !Qt.openUrlExternally(panel.toUrl(Settings.configFile)))
                        panel.configMessage = qsTr("No program opened it. It is at %1").arg(panel.shortPath(Settings.configFile))
                }
                FocusRing { anchors.margins: 1 }
            }
            Item { width: 1; height: 14 }
            TextButton {
                x: -6
                text: qsTr("keyboard shortcuts")
                font.pixelSize: Theme.px(18)
                tip: Theme.key("shortcuts")
                onClicked: panel.shortcutsWanted()
                FocusRing { anchors.margins: 1 }
            }
        }
    }
}
