import QtQuick 2.12

Rectangle {
    id: box
    property alias value: input.text
    property string placeholder
    property bool search: false
    height: theme.controlHeight; radius: theme.wide ? 11 : 9
    color: theme.surface
    border.color: input.activeFocus ? theme.accentLine : theme.border
    Behavior on border.color { ColorAnimation { duration: theme.fast } }
    Ink { visible: box.search; x: theme.wide ? 11 : 9; width: theme.wide ? 18 : 16; anchors.verticalCenter: parent.verticalCenter; kind: "search"; ink: theme.muted }
    Label {
        anchors.fill: input
        text: box.placeholder
        visible: !input.text && !input.preeditText
        color: theme.muted
    }
    TextInput {
        id: input
        objectName: box.search ? "query" : "prefix"
        anchors.fill: parent
        anchors.leftMargin: box.search ? (theme.wide ? 40 : 31) : 8
        anchors.rightMargin: theme.controlHeight
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        selectByMouse: true
        color: theme.bright
        font.family: theme.fontFamily
        font.pixelSize: theme.textSize
        maximumLength: box.search ? 100 : 512
        inputMethodHints: box.search ? Qt.ImhNoPredictiveText : Qt.ImhUrlCharactersOnly | Qt.ImhNoAutoUppercase
        onAccepted: focus = false
    }
    MouseArea {
        anchors.fill: parent
        enabled: typeof qmlGlobal !== "undefined" || typeof keyBoard !== "undefined"
        onClicked: root.edit(input, box.placeholder)
    }
    Tool { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        width: theme.controlHeight; height: theme.controlHeight; kind: "clear"; label: "清空"; visible: !!input.text; onClicked: input.clear() }
}
