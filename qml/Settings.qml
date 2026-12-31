import QtQuick 2.12
import "DiscoverySort.js" as DiscoverySort

Flickable {
    id: view
    objectName: "preferences"
    property bool proxy: true
    property string modelName: ""
    property string sortMode: DiscoverySort.defaultMode
    readonly property int padding: theme.wide ? 14 : 11
    function reset() {
        if (!api) return
        proxy = api.proxyEnabled
        modelName = typeof api.modelOverride === "string" ? api.modelOverride : api.deviceModel
        sortMode = api.discoverySort || DiscoverySort.defaultMode
        address.value = api.proxyPrefix
        contentY = 0
    }
    clip: true
    boundsBehavior: Flickable.StopAtBounds
    contentWidth: width
    contentHeight: footer.y + footer.height + 8

    Rectangle {
        id: sortPanel
        width: view.width; height: sortOptions.y + sortOptions.height + view.padding
        radius: theme.radius; color: theme.surface
        Row {
            id: sortTitle
            x: view.padding; y: view.padding
            height: theme.wide ? theme.controlHeight : 23
            spacing: theme.wide ? 9 : 7
            Ink { width: theme.wide ? 20 : 17; kind: "store"; anchors.verticalCenter: parent.verticalCenter }
            Label { height: parent.height; text: "发现页排序"; color: theme.bright; font.weight: Font.Medium }
        }
        Row {
            id: sortOptions
            x: theme.wide ? sortTitle.x + sortTitle.width + theme.gap : view.padding
            y: theme.wide ? view.padding : sortTitle.y + sortTitle.height + 8
            width: parent.width - x - view.padding; spacing: theme.wide ? 6 : 4
            Repeater {
                model: DiscoverySort.options
                Action {
                    objectName: "sort-" + modelData.value
                    width: (sortOptions.width - sortOptions.spacing * 2) / 3
                    label: modelData.label; selected: view.sortMode === modelData.value
                    Accessible.role: Accessible.RadioButton
                    Accessible.checked: selected
                    onClicked: view.sortMode = modelData.value
                }
            }
        }
    }
    Rectangle {
        id: networkPanel
        y: sortPanel.height + theme.gap
        width: theme.wide ? Math.floor((view.width - theme.gap) / 2) : view.width
        height: networkBody.height + view.padding * 2
        radius: theme.radius; color: theme.surface
        Column {
            id: networkBody
            x: view.padding; y: view.padding
            width: parent.width - view.padding * 2; spacing: theme.wide ? 11 : 8
            Item {
                width: parent.width; height: theme.wide ? 26 : 23
                Ink { width: theme.wide ? 20 : 17; kind: "network"; anchors.verticalCenter: parent.verticalCenter }
                Label { x: theme.wide ? 29 : 24; height: parent.height; text: "下载代理"; color: theme.bright; font.weight: Font.Medium }
                Rectangle {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: theme.wide ? 38 : 34; height: theme.wide ? 22 : 20; radius: height / 2
                    color: view.proxy ? theme.accent : theme.border
                    Behavior on color { ColorAnimation { duration: 150 } }
                    Rectangle {
                        width: parent.height - 4; height: width; radius: width / 2; color: theme.bright
                        y: 2; x: view.proxy ? parent.width - width - 2 : 2
                        Behavior on x { NumberAnimation { duration: 180; easing.type: Easing.OutCubic } }
                    }
                    MouseArea {
                        objectName: "proxySwitch"
                        anchors.fill: parent; anchors.margins: -5
                        onClicked: view.proxy = !view.proxy
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: "下载代理"
                        Accessible.checked: view.proxy
                        Accessible.onPressAction: view.proxy = !view.proxy
                    }
                }
            }
            Field { id: address; width: parent.width; placeholder: "HTTPS 代理前缀"; opacity: view.proxy ? 1 : 0.45; enabled: view.proxy
                Behavior on opacity { NumberAnimation { duration: theme.fast } }
            }
            Label {
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.2
                text: view.proxy ? "连接失败时，自动直连 GitHub" : "直接连接 GitHub"
                font.pixelSize: theme.smallSize; color: theme.muted
            }
        }
    }
    Rectangle {
        id: devicePanel
        x: theme.wide ? networkPanel.width + theme.gap : 0
        y: theme.wide ? networkPanel.y : networkPanel.y + networkPanel.height + theme.gap
        width: networkPanel.width; height: deviceBody.height + view.padding * 2
        radius: theme.radius; color: theme.surface
        Column {
            id: deviceBody
            x: view.padding; y: view.padding
            width: parent.width - view.padding * 2; spacing: theme.wide ? 11 : 8
            Item {
                width: parent.width; height: theme.wide ? 26 : 23
                Ink { width: theme.wide ? 20 : 17; kind: "device"; anchors.verticalCenter: parent.verticalCenter }
                Label { x: theme.wide ? 29 : 24; height: parent.height; text: "当前机型"; color: theme.bright; font.weight: Font.Medium }
            }
            Row {
                width: parent.width; spacing: theme.wide ? 6 : 4
                Repeater {
                    model: ["", "YDP02X", "YDP03X"]
                    Action {
                        objectName: modelData || "automatic"
                        width: (deviceBody.width - parent.spacing * 2) / 3
                        label: modelData || "自动"; selected: view.modelName === modelData
                        onClicked: view.modelName = modelData
                    }
                }
            }
            Label {
                width: parent.width; wrapMode: Text.Wrap; font.pixelSize: theme.smallSize; color: theme.muted; lineHeight: 1.2
                text: view.modelName ? "已手动选择 " + view.modelName : api && api.detectedModel ? "自动识别为 " + api.detectedModel :
                      "暂未识别机型，可手动选择；目前仅能安装两款设备通用的插件。"
            }
        }
    }
    Row {
        id: footer
        x: theme.wide ? Math.max(0, view.width - 284) : 0
        y: Math.max(networkPanel.y + networkPanel.height, devicePanel.y + devicePanel.height) + theme.gap
        width: theme.wide ? Math.min(284, view.width) : view.width
        spacing: theme.gap
        Action {
            objectName: "defaults"; width: (footer.width - footer.spacing) / 2
            label: "恢复默认"; kind: "undo"; flat: true
            onClicked: {
                address.value = "https://gh-proxy.com"
                view.proxy = true
                view.modelName = ""
                view.sortMode = DiscoverySort.defaultMode
            }
        }
        Action {
            objectName: "save"; width: (footer.width - footer.spacing) / 2
            label: "保存设置"; kind: "check"; primary: true
            enabled: !!api && !root.working
            onClicked: if (api.saveSettings(view.proxy, address.value, view.modelName, view.sortMode)) {
                root.navigate("shop")
                api.refreshCatalog()
            }
        }
    }
}
