import QtQuick

// Text in the chosen font. Set explicitly, because the desktop can reset the
// application-wide font after startup.
Text {
    font.family: Theme.family
    color: Theme.ink
    textFormat: Text.PlainText // names and entries are never markup
}
