import QtQuick 2.12

Item {
    id: button
    property string kind: ""
    property string label: ""
    property bool active: false
    property bool spinning: false
    property bool caption: false
    signal clicked()
    width: theme.toolSize
    height: theme.toolSize
    opacity: enabled || spinning ? 1 : 0.4
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.onPressAction: if (enabled) clicked()
    Behavior on opacity { NumberAnimation { duration: theme.fast } }
    Rectangle {
        anchors.centerIn: parent
        width: Math.max(0, (button.caption ? button.width : Math.min(button.width, button.height)) - 4)
        height: button.caption ? Math.max(0, button.height - 4) : width
        radius: button.kind === "back" ? width / 2 : theme.wide ? 12 : 8
        color: button.kind === "back" ? theme.surface : "transparent"
        scale: mouse.pressed ? 0.91 : 1
        Behavior on scale { NumberAnimation { duration: theme.fast; easing.type: Easing.OutCubic } }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: theme.accentTint; border.color: theme.accentLine
            opacity: button.active ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: theme.fast } }
        }
        Rectangle {
            anchors.fill: parent; radius: parent.radius
            color: theme.border; opacity: mouse.pressed ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: 90 } }
        }
        Column {
            anchors.centerIn: parent
            spacing: 3
            Item {
                anchors.horizontalCenter: parent.horizontalCenter
                width: theme.wide ? 21 : 19
                height: width
                // Keep both SVG colors loaded; selection changes opacity, never the image source.
                Ink {
                    anchors.fill: parent
                    kind: button.kind; spinning: button.spinning
                    ink: button.spinning && button.active ? theme.accentText : button.kind === "back" ? theme.text : theme.muted
                }
                Ink {
                    anchors.fill: parent
                    kind: button.kind; ink: theme.accentText
                    opacity: button.active && !button.spinning ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: theme.fast } }
                }
            }
            Label {
                visible: button.caption
                anchors.horizontalCenter: parent.horizontalCenter
                text: button.label; font.pixelSize: theme.captionSize
                color: button.active ? theme.accentText : theme.muted
                Behavior on color { ColorAnimation { duration: theme.fast } }
            }
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; onClicked: button.clicked() }
}
