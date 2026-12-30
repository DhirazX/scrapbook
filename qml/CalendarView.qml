import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

// A month of the journal at a glance. Days are "yyyy-MM-dd" strings throughout;
// dates are only ever built at local noon, so no time zone can shift them.
FocusScope {
    id: view

    required property string day
    required property string today
    required property list<string> marked
    property var previewOf: day => ""
    signal picked(string day)

    // Jumps to the open day's month and takes the keyboard.
    function show() {
        hovered = ""
        keysInUse = false
        moveTo(day)
        grid.forceActiveFocus()
    }

    property string cursor: today // the day the keyboard is on
    property string hovered: ""
    property bool keysInUse: false // the keyboard's place is only marked while it is being used
    readonly property string shownMonth: cursor.slice(0, 7)
    readonly property int year: Number(cursor.slice(0, 4))
    readonly property int month: Number(cursor.slice(5, 7)) - 1

    readonly property var entries: {
        const days = {}, months = {}
        let last = ""
        for (const d of marked) {
            days[d] = true
            const m = d.slice(0, 7)
            months[m] = (months[m] ?? 0) + 1
            if (d > last)
                last = d
        }
        return { days: days, months: months, last: last }
    }
    readonly property string firstDay: "1000-01-01"
    readonly property string lastDay: entries.last > today ? entries.last : today
    readonly property int firstWeekday: Qt.locale().firstDayOfWeek % 7
    readonly property int offset: (new Date(year, month, 1, 12).getDay() - firstWeekday + 7) % 7
    readonly property int daysInMonth: new Date(year, month + 1, 0, 12).getDate()

    function key(y, m, d): string {
        const date = new Date(y, m, d, 12)
        const two = n => String(n).padStart(2, "0")
        return String(date.getFullYear()).padStart(4, "0") + "-" + two(date.getMonth() + 1) + "-" + two(date.getDate())
    }
    function canPick(d): bool { return d <= today || entries.days[d] === true }
    function moveTo(d) { cursor = d < firstDay ? firstDay : d > lastDay ? lastDay : d }
    function moveDays(n) { moveTo(key(year, month, Number(cursor.slice(8)) + n)) }
    // Keeps the day of the month where the other month has it.
    function goToMonth(y, m) {
        const days = new Date(y, m + 1, 0, 12).getDate()
        moveTo(key(y, m, Math.min(Number(cursor.slice(8)), days)))
    }
    function turn(n) {
        hovered = ""
        goToMonth(year, month + n)
    }
    function pick(d) { if (canPick(d)) picked(d) }

    function longDate(d): string {
        const date = new Date(Number(d.slice(0, 4)), Number(d.slice(5, 7)) - 1, Number(d.slice(8)), 12)
        return Qt.locale().toString(date, "dddd, d MMMM")
    }
    // Markdown as calm running text.
    function plain(markdown): string {
        const out = []
        for (let line of String(markdown ?? "").slice(0, 1500).split("\n")) {
            if (/^\s*(```|~~~)/.test(line) || /^\s*([-*_])(\s*\1){2,}\s*$/.test(line))
                continue
            const own = /^\s*(#{1,6}\s|[-*+]\s|\d+[.)]\s)/.test(line)
            line = line.replace(/^\s*(>\s?)+/, "").replace(/^\s*#{1,6}\s+/, "")
                .replace(/^\s*[-*+]\s+/, "").replace(/^\s*\[[ xX]\]\s+/, "")
                .replace(/!?\[([^\]]*)\]\([^)]*\)/g, "$1")
                .replace(/(\*\*|__|~~)(?=\S)(.+?)\1/g, "$2")
                .replace(/(^|[^\w*])([*_])(?=\S)(.+?)\2(?![\w*])/g, "$1$3")
                .replace(/`+/g, "").replace(/\\([^\w\s])/g, "$1").replace(/\s+/g, " ").trim()
            if (line !== "")
                out.push({ text: line, own: own })
        }
        return out.map((l, i) => (i === 0 ? "" : l.own || out[i - 1].own ? "  ·  " : " ") + l.text).join("")
    }

    onShownMonthChanged: if (visible) settle.restart()
    NumberAnimation { id: settle; target: days; property: "opacity"; from: 0.25; to: 1; duration: 160; easing.type: Easing.OutQuad }

    // One month per wheel notch. A touchpad needs a clear swipe for each step, and
    // cannot take steps faster than they can be followed.
    WheelHandler {
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        target: null
        property real travelled: 0
        property real lastEvent: 0
        property real lastStep: 0
        onWheel: event => {
            if (event.phase === Qt.ScrollMomentum)
                return // a Mac glides on, and one swipe is one month
            const now = Date.now()
            const touchpad = event.pixelDelta.y !== 0
            const delta = touchpad ? event.pixelDelta.y : event.angleDelta.y
            const step = touchpad ? 160 : 120
            if (now - lastEvent > 400 || delta * travelled < 0)
                travelled = 0
            lastEvent = now
            if (touchpad && now - lastStep < 280)
                return
            travelled += delta
            if (Math.abs(travelled) < step)
                return
            const months = touchpad ? Math.sign(travelled) : Math.trunc(travelled / step)
            travelled = touchpad ? 0 : travelled - months * step
            lastStep = now
            view.turn(-months)
        }
    }

    // Everything is sized from the space there is; nothing depends on the month shown.
    readonly property bool small: height < 520 || width < 640
    readonly property real titleHeight: small ? 36 : 56
    readonly property real weekdaysHeight: small ? 20 : 30
    readonly property real yearHeight: small ? 34 : 46
    readonly property real previewHeight: small ? 46 : 92
    readonly property real gap: small ? 4 : 12
    readonly property real margin: small ? 6 : 16
    readonly property real cellHeight: Math.max(20, Math.min(84, Math.floor(
        (height - 2 * margin - titleHeight - weekdaysHeight - yearHeight - previewHeight - 2 * gap) / 6)))

    Column {
        id: sheet
        width: Math.min(view.width - (view.small ? 32 : 64), 800)
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(view.margin, (view.height - height) / 2)

        // ---- the month's name

        Item {
            width: parent.width
            height: view.titleHeight
            Row {
                anchors.verticalCenter: parent.verticalCenter
                x: (sheet.width / 7 - 24) / 2 * (view.small ? 0.4 : 0.5)
                spacing: 10
                InkText {
                    id: monthName
                    text: Qt.locale().standaloneMonthName(view.month)
                    font.pixelSize: Theme.px(view.small ? 25 : 36)
                }
                InkText {
                    anchors.baseline: monthName.baseline
                    text: view.year
                    color: Theme.faint
                    font.pixelSize: Theme.px(view.small ? 18 : 24)
                }
            }
            Row {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 2
                TextButton {
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("today")
                    tip: qsTr("Home")
                    opacity: view.cursor === view.today ? 0 : 1
                    enabled: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: 120 } }
                    onClicked: { view.moveTo(view.today); grid.forceActiveFocus() }
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    icon.name: "left"; iconSize: view.small ? 20 : 24
                    text: qsTr("Previous month (Page Up)")
                    onClicked: view.turn(-1)
                }
                IconButton {
                    anchors.verticalCenter: parent.verticalCenter
                    icon.name: "right"; iconSize: view.small ? 20 : 24
                    text: qsTr("Next month (Page Down)")
                    enabled: view.shownMonth < view.lastDay.slice(0, 7)
                    opacity: enabled ? 1 : 0.3
                    onClicked: view.turn(1)
                }
            }
        }

        Row {
            height: view.weekdaysHeight
            Repeater {
                model: 7
                InkText {
                    required property int index
                    width: sheet.width / 7
                    height: parent.height
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    text: Qt.locale().standaloneDayName((view.firstWeekday + index) % 7, Locale.ShortFormat).toLowerCase()
                    color: Theme.faint
                    font.pixelSize: Theme.px(view.small ? 14 : 17)
                }
            }
        }

        // ---- the days; always room for six weeks, so nothing below ever moves

        Control { // for focusReason, which a plain Item does not have
            id: grid
            width: parent.width
            height: view.cellHeight * 6
            focus: true
            activeFocusOnTab: true
            onActiveFocusChanged: if (activeFocus && (focusReason === Qt.TabFocusReason || focusReason === Qt.BacktabFocusReason)) view.keysInUse = true
            Accessible.role: Accessible.Table
            Accessible.name: qsTr("Days")

            Keys.onPressed: event => {
                if (event.modifiers & (Qt.ControlModifier | Qt.AltModifier | Qt.MetaModifier))
                    return
                const steps = { [Qt.Key_Left]: -1, [Qt.Key_Right]: 1, [Qt.Key_Up]: -7, [Qt.Key_Down]: 7 }
                if (event.key in steps)
                    view.moveDays(steps[event.key])
                else if (event.key === Qt.Key_PageUp)
                    view.turn(-1)
                else if (event.key === Qt.Key_PageDown)
                    view.turn(1)
                else if (event.key === Qt.Key_Home)
                    view.moveTo(view.today)
                else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space)
                    view.pick(view.cursor)
                else
                    return
                view.keysInUse = true
                view.hovered = "" // the keyboard has taken over from the mouse
                event.accepted = true
            }

            Item {
                id: days
                anchors.fill: parent

                // Marks for single days, placed on the cell they belong to.
                component Mark: Shape {
                    id: mark
                    property string on
                    readonly property int cell: view.offset + Number(on.slice(8)) - 1
                    property alias stroke: line.strokeColor
                    property alias fill: line.fillColor
                    property alias path: svg.path
                    property real line: 1.8
                    readonly property real across: Math.min(view.cellHeight, sheet.width / 7) * reach
                    property real reach: 0.94
                    visible: on.slice(0, 7) === view.shownMonth
                    width: 48; height: 48
                    x: (cell % 7 + 0.5) * sheet.width / 7 - 24
                    y: (Math.floor(cell / 7) + 0.5) * view.cellHeight - 24
                    scale: across / 48
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        id: line
                        strokeWidth: mark.line / mark.scale
                        strokeColor: "transparent"
                        fillColor: "transparent"
                        capStyle: ShapePath.RoundCap
                        joinStyle: ShapePath.RoundJoin
                        PathSvg { id: svg }
                    }
                }
                Mark { // the open day
                    on: view.day
                    fill: Theme.selection
                    path: "M25.4 3.6C36.6 3.2 44.6 12 44.4 23.4C44.2 35.4 36.2 44.6 24.4 44.4C12.4 44.2 3.8 36 3.7 24.6C3.6 13 12.8 4 25.4 3.6Z"
                }
                Mark { // today, ringed by hand
                    on: view.today
                    stroke: Theme.accent
                    path: "M31.5 4.6C20.4 1.2 8.6 6.2 4.6 16.6C0.6 27.6 6.2 39.6 17 43.6C28.2 47.6 40.4 42 44 31C47.4 20 41 7.6 27.6 3.4"
                }
                Mark { // where the keyboard is
                    on: view.cursor
                    line: 1.3
                    reach: 1.1 // just around the other marks
                    stroke: grid.activeFocus && view.keysInUse ? Theme.faint : "transparent"
                    path: "M8.6 4.2C18.8 3.7 29.2 3.7 39.4 4.1Q43.6 4.3 43.8 8.5C44.2 18.8 44.2 29 43.8 39.4Q43.6 43.6 39.4 43.8C29.2 44.2 18.8 44.2 8.6 43.8Q4.4 43.6 4.2 39.4C3.8 29 3.8 18.8 4.2 8.5Q4.4 4.3 9.4 4.2"
                }

                Repeater {
                    model: 42
                    AbstractButton {
                        id: cell
                        required property int index
                        readonly property int number: index - view.offset + 1
                        readonly property bool inMonth: number >= 1 && number <= view.daysInMonth
                        readonly property string dayKey: inMonth ? view.shownMonth + "-" + String(number).padStart(2, "0") : ""
                        readonly property bool written: view.entries.days[dayKey] === true
                        readonly property bool open: inMonth && view.canPick(dayKey)

                        x: (index % 7) * width
                        y: Math.floor(index / 7) * height
                        width: sheet.width / 7
                        height: view.cellHeight
                        visible: inMonth
                        enabled: open
                        focusPolicy: Qt.NoFocus
                        Accessible.name: inMonth ? view.longDate(dayKey) + (written ? ", " + qsTr("written") : "") : ""
                        onClicked: view.pick(dayKey)
                        onHoveredChanged: {
                            if (hovered) {
                                view.hovered = dayKey
                                view.keysInUse = false
                            }
                            else if (view.hovered === dayKey)
                                view.hovered = ""
                        }

                        HoverHandler { enabled: cell.open; cursorShape: Qt.PointingHandCursor }

                        InkText {
                            anchors { horizontalCenter: parent.horizontalCenter; verticalCenter: parent.verticalCenter; verticalCenterOffset: -view.cellHeight * 0.06 }
                            text: cell.number
                            font.pixelSize: Theme.px(Math.max(14, Math.min(26, view.cellHeight * 0.4)))
                            color: cell.open && view.hovered === cell.dayKey ? Theme.accent : cell.open ? Theme.ink : Theme.faint
                            Behavior on color { ColorAnimation { duration: 150 } }
                            opacity: cell.open ? 1 : 0.45
                        }
                        Rectangle {
                            anchors.horizontalCenter: parent.horizontalCenter
                            y: view.cellHeight * 0.74
                            width: Math.max(5, Math.min(7, view.cellHeight * 0.1))
                            height: width
                            radius: width / 2
                            visible: cell.written
                            color: Theme.accent
                        }
                    }
                }
            }
        }

        Item { width: 1; height: view.gap }

        // ---- the year, for jumping around

        Row {
            id: yearRow
            width: parent.width
            height: view.yearHeight
            readonly property real side: view.small ? 40 : 58

            component YearButton: TextButton {
                property int to
                width: yearRow.side
                height: yearRow.height
                padding: 0
                leftPadding: 2
                topPadding: view.small ? 3 : 6
                text: to
                font.pixelSize: Theme.px(view.small ? 13 : 16)
                Accessible.name: qsTr("Go to %1").arg(to)
                onClicked: view.goToMonth(to, view.month)
            }
            YearButton { to: view.year - 1; enabled: to >= 1000 }

            Repeater {
                model: 12
                AbstractButton {
                    id: monthButton
                    required property int index
                    readonly property string monthKey: view.key(view.year, index, 1).slice(0, 7)
                    readonly property int count: view.entries.months[monthKey] ?? 0
                    readonly property bool current: index === view.month
                    width: (yearRow.width - 2 * yearRow.side) / 12
                    height: yearRow.height
                    enabled: monthKey <= view.lastDay.slice(0, 7)
                    focusPolicy: Qt.TabFocus
                    Accessible.name: Qt.locale().standaloneMonthName(index) + ", " + qsTr("%n entries", "", count)
                    onClicked: view.goToMonth(view.year, index)
                    HoverHandler { cursorShape: Qt.PointingHandCursor }

                    InkText {
                        id: monthLabel
                        anchors.horizontalCenter: parent.horizontalCenter
                        y: view.small ? 3 : 6
                        text: Qt.locale().standaloneMonthName(monthButton.index, Locale.ShortFormat).slice(0, 3).toLowerCase()
                        color: monthButton.hovered || monthButton.visualFocus ? Theme.accent : monthButton.current ? Theme.ink : Theme.faint
                        Behavior on color { ColorAnimation { duration: 150 } }
                        opacity: monthButton.enabled ? 1 : 0.4
                        font.pixelSize: Theme.px(view.small ? 13 : 16)
                        font.underline: monthButton.visualFocus
                    }
                    // One, two or three specks: a little, some, a lot.
                    Row {
                        anchors { horizontalCenter: parent.horizontalCenter; top: monthLabel.bottom; topMargin: 3 }
                        spacing: 3
                        Repeater {
                            model: monthButton.count === 0 ? 0 : monthButton.count < 5 ? 1 : monthButton.count < 15 ? 2 : 3
                            Rectangle { width: view.small ? 3 : 4; height: width; radius: width / 2; color: Theme.accent; opacity: monthButton.current ? 1 : 0.55 }
                        }
                    }
                }
            }

            YearButton {
                to: view.year + 1
                enabled: to <= Number(view.lastDay.slice(0, 4))
                opacity: enabled ? 1 : 0
            }
        }

        Item { width: 1; height: view.gap }

        // ---- the beginning of the day under the mouse or keyboard

        Item {
            id: preview
            width: parent.width
            height: view.previewHeight
            readonly property string about: view.hovered !== "" ? view.hovered : view.cursor
            readonly property bool written: view.entries.days[about] === true
            readonly property string text: written && view.visible ? view.plain(view.previewOf(about)) : ""

            Rectangle { width: parent.width; height: 1; color: Theme.rule }
            InkText {
                id: previewDay
                y: view.small ? 4 : 10
                text: view.longDate(preview.about)
                color: preview.written ? Theme.accent : Theme.faint
                font.pixelSize: Theme.px(view.small ? 14 : 17)
            }
            InkText {
                anchors { left: parent.left; right: parent.right; top: previewDay.bottom; topMargin: view.small ? 0 : 2 }
                textFormat: Text.PlainText
                text: preview.text !== "" ? preview.text : preview.written ? qsTr("No words to show.")
                    : preview.about > view.today ? qsTr("Not here yet.") : qsTr("Nothing written.")
                color: preview.text !== "" ? Theme.ink : Theme.faint
                font.pixelSize: Theme.px(view.small ? 15 : 18)
                wrapMode: Text.Wrap
                maximumLineCount: view.small ? 1 : 2
                elide: Text.ElideRight
            }
        }
    }
}
