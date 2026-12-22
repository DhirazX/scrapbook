import QtQuick
import QtQuick.Controls.Basic

Popup {
    id: panel

    required property string day
    required property string today
    required property list<string> marked
    signal picked(string day)

    property int year
    property int month // 0 to 11

    readonly property int firstWeekday: Qt.locale().firstDayOfWeek % 7

    function key(y, m, d) {
        const date = new Date(y, m, d, 12)
        const two = n => String(n).padStart(2, "0")
        return String(date.getFullYear()).padStart(4, "0") + "-" + two(date.getMonth() + 1) + "-" + two(date.getDate())
    }
    function turn(months) {
        const date = new Date(year, month + months, 1, 12)
        year = date.getFullYear()
        month = date.getMonth()
    }

    onAboutToShow: {
        year = Number(day.slice(0, 4))
        month = Number(day.slice(5, 7)) - 1
    }

    padding: 16
    focus: true
    background: Rectangle { color: Theme.card; border.color: Theme.rule; radius: 10 }

    contentItem: Column {
        spacing: 8

        Item {
            width: parent.width
            height: 34
            TextButton { text: "‹"; font.pixelSize: 24; onClicked: panel.turn(-1) }
            InkText {
                anchors.centerIn: parent
                text: Qt.locale().standaloneMonthName(panel.month) + " " + panel.year
                color: Theme.ink
                font.pixelSize: 20
            }
            TextButton { anchors.right: parent.right; text: "›"; font.pixelSize: 24; onClicked: panel.turn(1) }
        }

        Grid {
            columns: 7
            Repeater {
                model: 7
                InkText {
                    required property int index
                    width: 42; height: 26
                    horizontalAlignment: Text.AlignHCenter
                    text: Qt.locale().standaloneDayName((panel.firstWeekday + index) % 7, Locale.ShortFormat).slice(0, 2)
                    color: Theme.faint
                    font.pixelSize: 15
                }
            }
            Repeater {
                model: 42
                AbstractButton {
                    id: cell
                    required property int index
                    readonly property int offset: (new Date(panel.year, panel.month, 1, 12).getDay() - panel.firstWeekday + 7) % 7
                    readonly property int number: index - offset + 1
                    readonly property string dayKey: panel.key(panel.year, panel.month, number)
                    readonly property bool inMonth: Number(dayKey.slice(5, 7)) === panel.month + 1
                    readonly property bool current: dayKey === panel.day
                    width: 42; height: 40
                    onClicked: panel.picked(dayKey)

                    background: Rectangle {
                        anchors { fill: parent; margins: 2 }
                        radius: 8
                        color: cell.current ? Theme.accent : cell.hovered || cell.visualFocus ? Theme.selection : "transparent"
                        border.width: cell.dayKey === panel.today ? 1 : 0
                        border.color: Theme.accent
                    }
                    contentItem: InkText {
                        text: Number(cell.dayKey.slice(8))
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        color: cell.current ? Theme.card : cell.inMonth ? Theme.ink : Theme.faint
                        font.pixelSize: 17
                    }
                    Rectangle {
                        anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 5 }
                        width: 5; height: 5; radius: 3
                        visible: panel.marked.includes(cell.dayKey)
                        color: cell.current ? Theme.card : Theme.accent
                    }
                    HoverHandler { cursorShape: Qt.PointingHandCursor }
                }
            }
        }
    }
}
