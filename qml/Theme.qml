pragma Singleton
import QtQuick

QtObject {
    readonly property bool dark: Settings.colorMode === Settings.Dark
        || (Settings.colorMode === Settings.FollowSystem && Application.styleHints.colorScheme === Qt.Dark)

    readonly property color paper: dark ? "#211e1b" : "#fbf6ec"
    readonly property color card: dark ? "#2b2723" : "#fffdf8"
    readonly property color rule: dark ? "#37322c" : "#e4dccb"
    readonly property color ink: dark ? "#e9e0d2" : "#2f2a26"
    readonly property color faint: dark ? "#8f8577" : "#978d7f"  // quiet interface text
    readonly property color marker: dark ? "#6f675c" : "#b5ab9c" // Markdown markers
    readonly property color accent: accentOf(Settings.accent)
    readonly property color selection: dark ? Qt.tint(paper, Qt.alpha(accent, 0.45)) : Qt.tint(paper, Qt.alpha(accent, 0.3))

    function accentOf(which): color {
        const light = ["#c4623f", "#5f7f4a", "#3f7391", "#8a5480"]
        const night = ["#e08a66", "#9dbb82", "#7fb3d1", "#c795bd"]
        return (dark ? night : light)[which]
    }

    // Board colours, in the order of Element::Color: ink, red, orange, green, blue, purple.
    readonly property list<color> boardColors: dark
        ? ["#e9e0d2", "#f08a80", "#f0b35e", "#9dbb82", "#7fb3d1", "#c795bd"]
        : ["#2f2a26", "#cf4a3f", "#d9851f", "#4f8a4a", "#2f76a6", "#8a5490"]

    readonly property string family: "Excalifont"
    // What entries and notes are written in; the interface and drawings stay in the one above.
    readonly property string writingFamily: Fonts.family(Settings.writingFont)
    // Letters differ in size between fonts at the same pixel size; these look alike.
    readonly property int writingSize: Settings.writingFont === Settings.NerdFont ? [16, 20, 24][Settings.textSize] : textSize
    readonly property int columnWidth: 720
    readonly property int textSize: [18, 22, 26][Settings.textSize]
    // Every line of an entry is exactly this tall, so it sits on the paper's rules.
    readonly property int lineHeight: [32, 38, 45][Settings.textSize]
}
