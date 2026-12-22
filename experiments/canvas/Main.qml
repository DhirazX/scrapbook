import QtQuick

Window {
    id: root
    width: 1600
    height: 900
    visible: true
    title: "canvas experiment"
    color: "#fbf6ec"

    property int fps: 0

    CanvasItem {
        id: canvas
        objectName: "canvas"
        anchors.fill: parent
        focus: true
    }
    Rectangle {
        anchors.fill: readout
        anchors.margins: -8
        color: "#e8fbf6ec"
        radius: 6
    }
    Text {
        id: readout
        x: 16
        y: 16
        font.pixelSize: 15
        text: root.fps + " fps (0 = idle)   "
              + canvas.elementCount + " elements   " + canvas.zoomPercent + "%\n"
              + "left drag: draw   space/middle drag, two fingers: pan   wheel, pinch: zoom"
    }
}
