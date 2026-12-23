import QtQuick
import QtQuick.Shapes

// The scrapbook mark: a tilted page with a doodle that runs off its edge.
// packaging/scrapbook.svg is the same drawing; keep them in step.
Item {
    id: logo

    property real size: 26
    property real strokeWidth: 1.8

    implicitWidth: size
    implicitHeight: size
    Accessible.ignored: true

    component Line: ShapePath {
        strokeWidth: logo.strokeWidth * 28 / logo.size
        fillColor: "transparent"
        capStyle: ShapePath.RoundCap
        joinStyle: ShapePath.RoundJoin
    }

    Shape {
        width: 28
        height: 28
        anchors.centerIn: parent
        scale: logo.size / 28
        preferredRendererType: Shape.CurveRenderer

        Line {
            strokeColor: Theme.ink
            PathSvg { path: "M20.9 11.2C20.8 10 20.6 8.9 20.4 7.7C18.9 6.2 17.4 4.8 15.8 3.4C12.1 3.8 8.4 4.4 4.7 5.1Q3.2 5.4 3.4 6.9C4 12.3 4.7 17.6 5.5 22.9Q5.7 24.4 7.2 24.2C11.9 23.7 16.6 23 21.2 22.2Q22.6 21.9 22.4 20.6M15.6 3.7C15.8 5.2 16.1 6.6 16.4 8.1C17.8 8 19.1 7.8 20.4 7.6" }
        }
        Line {
            strokeColor: Theme.accent
            PathSvg { path: "M7.7 19.3C8.2 14.6 11.4 10.6 13 12.1C14.7 13.9 11.6 20.3 11.9 18.3C12.4 15.2 17 11.3 18.4 13.1C19.7 14.9 17.4 18.4 19.6 18.4C21.7 18.3 24 16.5 25.7 14.2" }
        }
    }
}
