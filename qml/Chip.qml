import QtQuick 2.12

Rectangle {
    id: chip
    property string text: ""
    property string kind: ""
    property color ink: theme.accentText
    property color tint: theme.accentTint
    width: Math.ceil(caption.implicitWidth) + (kind ? (theme.wide ? 34 : 28) : 14)
    height: theme.wide ? 23 : 19
    radius: 6
    color: tint
    Ink {
        x: 7; anchors.verticalCenter: parent.verticalCenter
        visible: !!chip.kind; kind: chip.kind; ink: chip.ink; width: theme.wide ? 13 : 11
    }
    Label {
        id: caption
        x: chip.kind ? (theme.wide ? 25 : 21) : 7
        height: parent.height; text: chip.text; color: chip.ink; font.pixelSize: theme.captionSize
    }
}
