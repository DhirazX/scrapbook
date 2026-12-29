pragma Singleton
import QtQuick

QtObject {
    readonly property bool dark: Settings.colorMode === Settings.Dark
        || (Settings.colorMode === Settings.FollowSystem && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color paper: dark ? "#181a1f" : lightPaper
    readonly property color sidebar: dark ? "#14161a" : "#f5eee0"
    readonly property color card: dark ? "#252830" : "#fffdf8"
    readonly property color rule: dark ? "#343842" : lightRule
    readonly property color ink: dark ? "#ebe6da" : "#2f2a26"
    readonly property color faint: dark ? "#9a9da8" : lightFaint  // quiet interface text
    readonly property color marker: dark ? "#737784" : "#b5ab9c" // Markdown markers
    readonly property color accent: accentOf(Settings.accent)
    readonly property color selection: dark ? Qt.tint(paper, Qt.alpha(accent, 0.26)) : Qt.tint(paper, Qt.alpha(accent, 0.3))

    function accentOf(which): color {
        const night = ["#f0956c", "#a5c98a", "#82bde0", "#d3a0ca"]
        return dark ? night[which] : lightAccents[which]
    }

    // Board colours, in the order of Element::Color: ink, red, orange, green, blue, purple.
    readonly property list<color> boardColors: dark
        ? ["#ebe6da", "#f58d83", "#f4ba66", "#a5c98a", "#82bde0", "#d3a0ca"]
        : lightBoardColors

    // What is exported looks like this in dark mode too.
    readonly property color lightPaper: "#fbf6ec"
    readonly property color lightRule: "#e4dccb"
    readonly property color lightFaint: "#978d7f"
    readonly property list<color> lightAccents: ["#c4623f", "#5f7f4a", "#3f7391", "#8a5480"]
    readonly property color lightAccent: lightAccents[Settings.accent]
    readonly property list<color> lightBoardColors: ["#2f2a26", "#cf4a3f", "#d9851f", "#4f8a4a", "#2f76a6", "#8a5490"]

    readonly property string family: Fonts.family(Settings.writingFont)
    // Drawings stay handwritten: the size of their texts is saved, and boxes are drawn around them.
    readonly property string drawingFamily: "Excalifont"
    // Letters differ in size between fonts at the same pixel size; these look alike.
    readonly property int writingSize: zoomed(Settings.writingFont === Settings.NerdFont ? [16, 20, 24][Settings.textSize] : [18, 22, 26][Settings.textSize])
    function zoomed(size: real): int { return Math.round(size * Settings.writingZoom / 100) }
    function px(size: real): int { return Math.round(size * [1, 1.05, 0.94][Settings.writingFont]) } // for the interface
    readonly property int columnWidth: [720, 1040, 0][Settings.writingWidth] // 0: as wide as there is room
    // Every line of an entry is exactly this tall, so it sits on the paper's rules.
    readonly property int lineHeight: zoomed([32, 38, 45][Settings.textSize])
}
