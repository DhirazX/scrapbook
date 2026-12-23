import QtQuick

// How popups appear. They vanish at once, so that keys never wait for an animation.
Transition {
    NumberAnimation { property: "opacity"; from: 0; to: 1; duration: 130; easing.type: Easing.OutQuad }
    NumberAnimation { property: "scale"; from: 0.965; to: 1; duration: 190; easing.type: Easing.OutCubic }
}
