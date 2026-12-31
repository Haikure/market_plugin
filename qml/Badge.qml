import QtQuick 2.12

Rectangle {
    property string url
    width: theme.wide ? 44 : 34; height: width; radius: width * 0.28
    color: theme.accentTint
    Ink { anchors.centerIn: parent; visible: image.status !== Image.Ready; width: parent.width * 0.55 }
    Image {
        id: image
        anchors.fill: parent
        source: parent.url
        fillMode: Image.PreserveAspectFit
        sourceSize: Qt.size(80, 80)
        asynchronous: true
        opacity: status === Image.Ready ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: theme.normal } }
    }
}
