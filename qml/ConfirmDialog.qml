import QtQuick 2.12

Item {
    id: dialog
    anchors.fill: parent
    z: 90
    property bool open: false
    property string operation: "install"
    property string plugin: ""
    property int pendingCount: 0
    property bool marketSelf: false
    property bool qmlOnly: false
    readonly property bool danger: operation === "remove"
    readonly property bool restart: operation === "restart"
    signal accepted()
    signal cancelled()
    opacity: open ? 1 : 0
    visible: open || opacity > 0.001
    enabled: open
    Behavior on opacity { NumberAnimation { duration: 150 } }
    Rectangle { anchors.fill: parent; color: "#C20D0E14" }
    MouseArea { anchors.fill: parent; onClicked: dialog.cancelled() }
    Rectangle {
        id: panel
        anchors.centerIn: parent
        width: Math.min(parent.width - 28, theme.wide ? 424 : 304)
        height: theme.wide ? 190 : 148
        radius: theme.wide ? 18 : 14; color: theme.surface; border.color: theme.border
        scale: dialog.open ? 1 : 0.94
        transform: Translate { y: dialog.open ? 0 : 8; Behavior on y { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } } }
        Behavior on scale { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
        MouseArea { anchors.fill: parent }
        Rectangle {
            x: theme.wide ? 18 : 13; y: theme.wide ? 18 : 12
            width: theme.wide ? 36 : 30; height: width; radius: 10
            color: dialog.danger ? theme.dangerTint : theme.accentTint
            Ink { anchors.centerIn: parent; width: theme.wide ? 20 : 17; kind: dialog.restart ? "restart" : dialog.danger ? "remove" : "download"; ink: dialog.danger ? theme.danger : theme.accentText }
        }
        Label {
            x: theme.wide ? 65 : 53; y: theme.wide ? 16 : 10; width: parent.width - x - 14; height: theme.wide ? 24 : 20
            text: dialog.restart ? "重启应用" : dialog.danger ? "卸载插件" : dialog.operation === "update" ? "更新插件" : "安装插件"
            color: theme.bright; font.pixelSize: theme.titleSize; font.weight: Font.Medium
        }
        Label {
            x: theme.wide ? 65 : 53; y: theme.wide ? 42 : 30; width: parent.width - x - 14; height: theme.wide ? 18 : 15
            text: dialog.restart ? "仅重启 YoudaoDictPen，设备不会关机" : dialog.plugin
            color: theme.muted; font.pixelSize: theme.smallSize
        }
        Label {
            x: theme.wide ? 18 : 13; y: theme.wide ? 74 : 55; width: parent.width - x * 2
            wrapMode: Text.Wrap; lineHeight: 1.25; font.pixelSize: theme.textSize; color: theme.muted
            text: dialog.restart ? (dialog.pendingCount ? "重启将执行 " + dialog.pendingCount + " 项更新或卸载，无法撤销。" : "请先保存未完成的工作。") +
                                   "\n正在进行的 AI 请求会被取消。" :
                  dialog.danger ? (dialog.qmlOnly ? "标记后可撤销，点击「确认卸载」才会立即删除插件及其数据，无需重启。" : "重启主程序后删除插件目录，此前可以撤销。请先备份目录内的个人数据。") :
                  dialog.marketSelf ? "更新期间只能操作本次更新。准备完成后请重启应用，重启前可撤销。" :
                  dialog.operation === "update" ? "纯 QML 更新立即生效，含 SO 的更新需重启。按清单保留数据，其余内容会被替换。" :
                  "插件会在宿主进程中运行，请确认你信任它的来源。"
        }
        Row {
            x: theme.wide ? 18 : 12; y: parent.height - theme.controlHeight - (theme.wide ? 16 : 12)
            width: parent.width - x * 2; spacing: theme.gap
            Action { width: (parent.width - parent.spacing) / 2; label: "取消"; onClicked: dialog.cancelled() }
            Action {
                objectName: "confirm"; width: (parent.width - parent.spacing) / 2
                danger: dialog.danger; primary: !danger
                label: dialog.restart ? "确认重启" : danger ? "标记卸载" : dialog.operation === "update" ? "确认更新" : "确认安装"
                onClicked: dialog.accepted()
            }
        }
    }
}
