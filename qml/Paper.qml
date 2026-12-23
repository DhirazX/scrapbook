pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Shapes

// The page behind the journal text. Sits still behind the Flickable and is as big as
// the view; only one offset changes while scrolling, however long the entry is.
Item {
    id: paper

    required property int style // Settings.PaperStyle
    required property real lineHeight
    required property real contentY // negative while there is something above the text
    property real columnX: 0
    property real columnWidth: width

    readonly property int overhang: 24

    clip: true

    // Whole device pixels, so hairlines stay equally crisp at every scroll position.
    function snap(value: real): real {
        const ratio = Screen.devicePixelRatio
        return Math.round(value * ratio) / ratio
    }

    Item {
        id: pattern

        readonly property int row: Math.floor(paper.contentY / paper.lineHeight)
        readonly property int rows: Math.ceil(paper.height / paper.lineHeight) + 1
        // Where the text begins there is no line, nor anywhere above it.
        function printed(index: int): bool { return row + index > 0 }

        x: paper.snap(paper.columnX) - paper.overhang
        y: paper.snap(row * paper.lineHeight - paper.contentY)
        width: Math.round(paper.columnWidth) + paper.overhang * 2

        Loader {
            active: paper.style === Settings.Ruled
            sourceComponent: Item {
                Repeater {
                    model: pattern.rows
                    Rectangle {
                        required property int index
                        visible: pattern.printed(index)
                        y: index * paper.lineHeight
                        width: pattern.width
                        height: 1
                        color: Theme.rule
                    }
                }
            }
        }

        Loader {
            active: paper.style === Settings.Dotted
            sourceComponent: Item {
                id: dots
                readonly property int columns: Math.floor(pattern.width / paper.lineHeight) + 1
                readonly property real inset: Math.round((pattern.width - (columns - 1) * paper.lineHeight) / 2)
                // One stroke per row, dashed into round dots: far cheaper than an item per dot.
                Repeater {
                    model: pattern.rows
                    Shape {
                        id: dotRow
                        required property int index
                        // Clipping does not reliably cut curves, so rows outside the view are
                        // hidden instead: the first is at or above the top edge, and only
                        // the last can fall below the bottom.
                        visible: index > 0 && pattern.printed(index) && (index < pattern.rows - 1 || pattern.y + y < paper.height)
                        x: dots.inset
                        y: index * paper.lineHeight
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeWidth: 2.6
                            strokeColor: Qt.tint(Theme.rule, Qt.alpha(Theme.faint, 0.45))
                            fillColor: "transparent"
                            capStyle: ShapePath.RoundCap
                            strokeStyle: ShapePath.DashLine
                            dashPattern: [0.01, paper.lineHeight / strokeWidth - 0.01] // in stroke widths
                            startX: 0.5
                            startY: 0.5
                            PathLine { x: (dots.columns - 1) * paper.lineHeight + 1; y: 0.5 }
                        }
                    }
                }
            }
        }

        Loader {
            active: paper.style === Settings.Grid
            sourceComponent: Item {
                id: grid
                readonly property color line: Qt.alpha(Theme.rule, Theme.dark ? 0.8 : 0.65)
                readonly property int columns: Math.floor(pattern.width / paper.lineHeight)
                readonly property real span: columns * paper.lineHeight
                x: Math.round((pattern.width - span) / 2)
                Repeater {
                    model: pattern.rows
                    Rectangle {
                        required property int index
                        visible: pattern.printed(index)
                        y: index * paper.lineHeight
                        width: grid.span + 1
                        height: 1
                        color: grid.line
                    }
                }
                Repeater {
                    model: grid.columns + 1
                    Rectangle {
                        required property int index
                        x: index * paper.lineHeight
                        y: Math.max(0, -pattern.row) * paper.lineHeight
                        width: 1
                        height: Math.max(0, pattern.rows * paper.lineHeight - y)
                        color: grid.line
                    }
                }
            }
        }
    }
}
