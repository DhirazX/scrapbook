import QtQuick

// The sheet the journal is written on, as if drawn by hand; see src/app/paperimage.cpp.
Item {
    id: sheet

    required property real contentY // it moves with the writing, like the rules

    readonly property real ratio: Screen.devicePixelRatio
    // Where this starts in the window, which need not be a whole device pixel.
    readonly property real windowY: { height; return mapToItem(null, 0, 0).y }

    clip: true

    Image {
        readonly property real tile: implicitHeight / sheet.ratio
        // One image pixel to one device pixel, so the strokes stay sharp at any scaling.
        scale: 1 / sheet.ratio
        transformOrigin: Item.TopLeft
        smooth: false
        y: Math.round((sheet.windowY - sheet.contentY % tile) * sheet.ratio) / sheet.ratio - sheet.windowY
        width: Math.ceil(sheet.width * sheet.ratio)
        height: Math.ceil((sheet.height + tile) * sheet.ratio) + 1
        source: "image://paper/drawn/" + Theme.paper.toString().slice(1) + "/" + Theme.ink.toString().slice(1) + "/" + sheet.ratio
        fillMode: Image.Tile
        horizontalAlignment: Image.AlignLeft
        verticalAlignment: Image.AlignTop
    }
}
