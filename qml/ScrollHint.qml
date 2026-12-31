import QtQuick 2.12

Rectangle {
    property var view
    anchors.right: parent.right
    width: 2
    radius: 1
    color: theme.accentText
    height: view && view.contentHeight > 0 ? Math.max(16, parent.height * Math.min(1, view.height / view.contentHeight)) : 0
    y: view && view.contentHeight > view.height ? Math.max(0, Math.min(1, view.contentY / (view.contentHeight - view.height))) * (parent.height - height) : 0
    opacity: view && view.contentHeight > view.height + 1 ? (view.moving ? 0.75 : 0.22) : 0
    Behavior on opacity { NumberAnimation { duration: theme.normal } }
}
