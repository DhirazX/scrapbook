pragma Singleton
import QtQuick

QtObject {
    readonly property bool dark: Settings.colorMode === Settings.Dark
        || (Settings.colorMode === Settings.FollowSystem && Application.styleHints.colorScheme === Qt.Dark)

    // What the user's config.toml sets; everything else is as below.
    readonly property var light: Settings.lightColors
    readonly property var night: Settings.darkColors
    readonly property bool ownFont: Settings.customFont !== ""
    readonly property bool ownAccent: (dark ? night : light).accent !== undefined
    readonly property var keys: Settings.keys
    function key(action: string): string { return Shortcuts.shown(keys[action][0] ?? "") } // to show; "" if it has none
    function withKey(text: string, action: string): string {
        const shown = key(action)
        return shown === "" ? text : text + " (" + shown + ")"
    }

    readonly property color paper: dark ? night.paper ?? "#181a1f" : lightPaper
    readonly property color sidebar: dark ? night.sidebar ?? "#14161a" : light.sidebar ?? "#f5eee0"
    readonly property color card: dark ? night.card ?? "#252830" : light.card ?? "#fffdf8"
    readonly property color rule: dark ? night.rule ?? "#343842" : lightRule
    readonly property color ink: dark ? night.ink ?? "#ebe6da" : light.ink ?? "#2f2a26"
    readonly property color faint: dark ? night.faint ?? "#9a9da8" : lightFaint  // quiet interface text
    readonly property color marker: dark ? night.marker ?? "#737784" : light.marker ?? "#b5ab9c" // Markdown markers
    readonly property color accent: (dark ? night : light).accent ?? accentOf(Settings.accent)
    readonly property color selection: dark ? Qt.tint(paper, Qt.alpha(accent, 0.26)) : Qt.tint(paper, Qt.alpha(accent, 0.3))

    function accentOf(which): color {
        return dark ? ["#f0956c", "#a5c98a", "#82bde0", "#d3a0ca"][which] : lightAccents[which]
    }

    // Board colours, in the order of Element::Color: ink, red, orange, green, blue, purple.
    readonly property list<color> boardColors: dark
        ? [night.ink ?? "#ebe6da", night.red ?? "#f58d83", night.orange ?? "#f4ba66", night.green ?? "#a5c98a", night.blue ?? "#82bde0", night.purple ?? "#d3a0ca"]
        : lightBoardColors

    // What is exported looks like this in dark mode too.
    readonly property color lightPaper: light.paper ?? "#fbf6ec"
    readonly property color lightRule: light.rule ?? "#e4dccb"
    readonly property color lightFaint: light.faint ?? "#978d7f"
    readonly property list<color> lightAccents: ["#c4623f", "#5f7f4a", "#3f7391", "#8a5480"]
    readonly property color lightAccent: light.accent ?? lightAccents[Settings.accent]
    readonly property list<color> lightBoardColors: [light.ink ?? "#2f2a26", light.red ?? "#cf4a3f", light.orange ?? "#d9851f", light.green ?? "#4f8a4a", light.blue ?? "#2f76a6", light.purple ?? "#8a5490"]

    readonly property string family: ownFont ? Settings.customFont : Fonts.family(Settings.writingFont)
    // Drawings stay handwritten: the size of their texts is saved, and boxes are drawn around them.
    readonly property string drawingFamily: "Excalifont"
    // Letters differ in size between fonts at the same pixel size; these look alike.
    readonly property int writingSize: zoomed(baseSize)
    readonly property int baseSize: Settings.customSize > 0 ? Settings.customSize
        : ownFont || Settings.writingFont === Settings.NerdFont ? [16, 20, 24][Settings.textSize] : [18, 22, 26][Settings.textSize]
    function zoomed(size: real): int { return Math.round(size * Settings.writingZoom / 100) }
    function px(size: real): int { return Math.round(size * (ownFont ? 0.94 : [1, 1.05, 0.94][Settings.writingFont])) } // for the interface
    readonly property int columnWidth: Settings.customWidth > 0 ? Settings.customWidth : [720, 1040, 0][Settings.writingWidth] // 0: as wide as there is room
    // Every line of an entry is exactly this tall, so it sits on the paper's rules.
    readonly property int lineHeight: zoomed(Settings.customLineHeight > 0 ? Math.max(Settings.customLineHeight, baseSize * 1.5) // or headings are cut off
        : Settings.customSize > 0 ? baseSize * 1.73 : [32, 38, 45][Settings.textSize])
}
