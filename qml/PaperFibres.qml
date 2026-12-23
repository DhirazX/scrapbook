import QtQuick

// Realistic paper: Theme.paper with the grain from assets/paper. The first version of the
// journal's sheet, kept as an alternative to PaperDrawn.qml; JournalView.qml picks one.
// Drawn in every frame, so it is one solid layer and four narrow strips, no more.
Item {
    id: sheet

    required property real contentY // the grain moves with the writing, like the rules

    readonly property real ratio: Screen.devicePixelRatio
    // Where this starts in the window, which need not be a whole device pixel.
    readonly property real windowY: { height; return mapToItem(null, 0, 0).y }

    clip: true

    Image {
        readonly property real tile: implicitHeight / sheet.ratio
        // One image pixel to one device pixel, so the fibres stay sharp at any scaling.
        scale: 1 / sheet.ratio
        transformOrigin: Item.TopLeft
        smooth: false
        y: Math.round((sheet.windowY - sheet.contentY % tile) * sheet.ratio) / sheet.ratio - sheet.windowY
        width: Math.ceil(sheet.width * sheet.ratio)
        height: Math.ceil((sheet.height + tile) * sheet.ratio) + 1
        source: "image://paper/fibres/" + Theme.paper.toString().slice(1) + (Theme.dark ? "/0.085" : "/0.13")
        fillMode: Image.Tile
        horizontalAlignment: Image.AlignLeft
        verticalAlignment: Image.AlignTop
    }

    // The edges, a little darker. Light on the desk rather than part of the sheet, so they stay put.
    component Edge: Rectangle {
        id: edge
        required property bool across // from left to right, or the other way
        property bool far: false
        readonly property real strength: Theme.dark ? 0.14 : 0.033
        function shade(at: real): color { const t = far ? at : 1 - at; return Qt.rgba(0, 0, 0, strength * t * t * t) }
        gradient: Gradient {
            orientation: edge.across ? Gradient.Horizontal : Gradient.Vertical
            GradientStop { position: 0; color: edge.shade(0) }
            GradientStop { position: 0.2; color: edge.shade(0.2) }
            GradientStop { position: 0.4; color: edge.shade(0.4) }
            GradientStop { position: 0.6; color: edge.shade(0.6) }
            GradientStop { position: 0.8; color: edge.shade(0.8) }
            GradientStop { position: 1; color: edge.shade(1) }
        }
    }
    Edge { across: true; width: parent.width * 0.08; height: parent.height }
    Edge { across: true; far: true; width: parent.width * 0.08; height: parent.height; anchors.right: parent.right }
    Edge { across: false; width: parent.width; height: parent.height * 0.12 }
    Edge { across: false; far: true; width: parent.width; height: parent.height * 0.12; anchors.bottom: parent.bottom }
}
