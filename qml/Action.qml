import QtQuick 2.12

Rectangle {
    id: control
    property string label: ""
    property string kind: ""
    property bool primary: false
    property bool danger: false
    property bool selected: false
    property bool flat: false
    property bool busy: false
    readonly property color ink: danger ? theme.danger : primary ? "#FFFFFF" : selected ? theme.accentText : theme.text
    readonly property bool hasIcon: kind.length > 0 || busy
    signal clicked()
    width: 100
    height: theme.controlHeight
    radius: theme.wide ? 10 : 8
    color: mouse.pressed ? (primary ? theme.accentLine : theme.border) : danger ? theme.dangerTint :
           primary ? theme.accent : selected ? theme.accentTint : flat ? "transparent" : theme.raised
    border.color: selected ? theme.accentLine : "transparent"
    opacity: enabled || busy ? 1 : 0.42
    scale: mouse.pressed ? (width > 100 ? 0.977 : 0.93) : 1
    Behavior on scale { NumberAnimation { duration: theme.fast; easing.type: Easing.OutCubic } }
    Behavior on color { ColorAnimation { duration: 95 } }
    Behavior on opacity { NumberAnimation { duration: theme.fast } }
    Accessible.name: label
    Accessible.role: Accessible.Button
    Accessible.onPressAction: if (enabled) clicked()
    TextMetrics { id: metrics; text: control.label; font: title.font }
    Row {
        anchors.centerIn: parent
        spacing: control.hasIcon && control.label ? 5 : 0
        Ink {
            visible: control.hasIcon
            kind: control.kind; ink: control.ink; spinning: control.busy
            width: theme.wide ? 17 : 15
            anchors.verticalCenter: parent.verticalCenter
        }
        Label {
            id: title
            width: Math.max(0, Math.min(Math.ceil(metrics.advanceWidth), control.width - (control.hasIcon ? (theme.wide ? 34 : 32) : 12)))
            text: control.label; color: control.ink; font.weight: control.primary ? Font.Medium : Font.Normal
            anchors.verticalCenter: parent.verticalCenter
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; onClicked: control.clicked() }
}
