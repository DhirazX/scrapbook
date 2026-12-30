import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Shapes

// The day at the top of a journal sheet, large, with a pen stroke under it.
Item {
    id: head

    required property JournalController controller
    signal stepped(int direction)
    signal calendarWanted()

    function dateOf(day: string): date { // at noon, so that no time zone can shift it
        return new Date(Number(day.slice(0, 4)), Number(day.slice(5, 7)) - 1, Number(day.slice(8)), 12)
    }
    readonly property date day: dateOf(controller.day)
    readonly property date today: dateOf(controller.today)
    readonly property int daysAgo: Math.round((today - day) / 86400000)

    AbstractButton {
        id: title
        anchors { left: parent.left; bottom: parent.bottom; bottomMargin: Math.round(head.height * 0.13) }
        focusPolicy: Qt.NoFocus
        Accessible.name: head.controller.title
        onClicked: head.calendarWanted()
        HoverHandler { cursorShape: Qt.PointingHandCursor }
        Hint { text: Theme.withKey(qsTr("Calendar"), "journal_calendar") }
        contentItem: Column {
            InkText {
                id: weekday
                text: Qt.locale().toString(head.day, "dddd")
                font.pixelSize: Theme.px(Math.max(38, Math.min(76, head.height * 0.32)))
            }
            Shape {
                id: underline
                width: weekday.width
                height: 14
                preferredRendererType: Shape.CurveRenderer
                // There and, more lightly, half the way back.
                ShapePath {
                    strokeColor: Theme.accent; strokeWidth: 2.6; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                    PathSvg { path: { const w = underline.width; return `M 1 6 C ${w * 0.2} 1 ${w * 0.42} 8 ${w * 0.62} 4 S ${w * 0.92} 2 ${w + 8} 4` } }
                }
                ShapePath {
                    strokeColor: Qt.alpha(Theme.accent, 0.55); strokeWidth: 1.8; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                    PathSvg { path: { const w = underline.width; return `M ${w + 8} 4 C ${w * 0.85} 10 ${w * 0.66} 8 ${w * 0.42} 11` } }
                }
            }
            InkText {
                topPadding: 4
                text: {
                    const date = Qt.locale().toString(head.day, head.day.getFullYear() === head.today.getFullYear() ? "d MMMM" : "d MMMM yyyy")
                    return head.daysAgo === 0 ? qsTr("today, %1").arg(date) : head.daysAgo === 1 ? qsTr("yesterday, %1").arg(date) : date
                }
                font.pixelSize: Theme.px(Math.max(18, Math.min(24, head.height * 0.11)))
                color: title.hovered ? Theme.accent : Theme.faint
                Behavior on color { ColorAnimation { duration: 150 } }
            }
        }
    }
    Row {
        anchors { right: parent.right; bottom: title.bottom }
        IconButton { icon.name: "left"; iconSize: 24; text: Theme.withKey(qsTr("Previous day"), "previous"); onClicked: head.stepped(-1) }
        IconButton {
            // Keeps its place, so the other one does not jump.
            opacity: enabled ? 1 : 0
            enabled: head.controller.canGoForward
            icon.name: "right"; iconSize: 24
            text: Theme.withKey(qsTr("Next day"), "next")
            onClicked: head.stepped(1)
        }
    }
}
