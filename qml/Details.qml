import QtQuick 2.12

Flickable {
    id: view
    objectName: "details"
    property var entry: ({})
    readonly property bool pending: !!entry.pending
    readonly property var preservePaths: entry.preserve_paths || []
    readonly property bool canInstall: !entry.duplicate && !!entry.listed && !!entry.compatible && (!entry.installed || !!entry.hasUpdate)
    readonly property bool canRemove: !entry.marketSelf && !!entry.installed && !pending && !entry.duplicate
    readonly property bool canConfirmRemove: entry.pending === "remove" && !!entry.qmlOnly && !entry.restartRequired && !entry.duplicate
    readonly property int padding: theme.wide ? 14 : 11
    clip: true
    contentWidth: width
    contentHeight: Math.max(summary.height, information.y + information.height) + 8
    boundsBehavior: Flickable.StopAtBounds

    Rectangle {
        id: summary
        y: theme.wide ? view.contentY : 0
        width: theme.wide ? 234 : view.width
        height: theme.wide ? 173 : 103
        radius: theme.radius; color: theme.surface
        Badge {
            id: badge
            x: view.padding; y: view.padding; width: theme.wide ? 49 : 36
            url: view.entry.iconUrl || ""
        }
        Label {
            x: badge.x + badge.width + 11; y: view.padding - 1
            height: theme.wide ? 28 : 23; width: parent.width - x - view.padding
            text: view.entry.name || ""; font.pixelSize: theme.headingSize; color: theme.bright; font.weight: Font.Medium
        }
        Label {
            x: badge.x + badge.width + 11; y: theme.wide ? 43 : 33
            height: theme.wide ? 18 : 16; width: parent.width - x - view.padding
            text: (view.entry.author || "未注明作者") + (!theme.wide && view.entry.version ? " · " + view.entry.version : "")
            font.pixelSize: theme.smallSize; color: theme.muted
        }
        Chip {
            id: state
            x: view.padding; y: 80; visible: theme.wide
            text: root.stateLabel(view.entry)
            kind: view.pending ? "clock" : view.entry.installed && !view.entry.hasUpdate ? "check" : ""
            ink: view.entry.installed && !view.entry.hasUpdate && !view.pending ? theme.success : theme.accentText
            tint: view.entry.installed && !view.entry.hasUpdate && !view.pending ? theme.successTint : theme.accentTint
        }
        Label {
            x: state.x + state.width + 9; y: 80; height: state.height
            width: parent.width - x - view.padding; visible: theme.wide
            font.pixelSize: theme.smallSize; color: theme.muted
            text: view.entry.version ? "v" + view.entry.version : "本地插件"
        }
        Row {
            id: actions
            x: view.padding; y: theme.wide ? 121 : 62
            width: parent.width - view.padding * 2; spacing: theme.gap
            Action {
                objectName: "primary"
                visible: view.pending || view.canInstall
                enabled: !!api && !root.working
                width: view.canConfirmRemove || (view.canRemove && view.canInstall) ? (actions.width - actions.spacing) / 2 : actions.width
                primary: true; kind: view.pending ? "undo" : "download"
                label: view.pending ? (view.entry.pending === "remove" ? "撤销卸载" : "撤销更新") : view.entry.installed ? "更新" : "安装"
                onClicked: {
                    if (view.pending) api.cancelPending(view.entry.id)
                    else root.confirmation = view.entry.installed ? "update" : "install"
                }
            }
            Action {
                objectName: "remove"; visible: view.canRemove || view.canConfirmRemove
                enabled: !!api && !root.working
                width: view.canConfirmRemove || view.canInstall ? (actions.width - actions.spacing) / 2 : actions.width
                danger: true; kind: "remove"; label: view.canConfirmRemove ? "确认卸载" : "卸载"
                onClicked: {
                    if (view.canConfirmRemove) api.confirmUninstall(view.entry.id)
                    else root.confirmation = "remove"
                }
            }
        }
        Label {
            x: view.padding; y: actions.y; height: theme.controlHeight; width: actions.width
            visible: !view.pending && !view.canInstall && !view.canRemove
            text: view.entry.marketSelf ? (view.entry.releaseStatus || "检查正式版") : view.entry.duplicate ? "插件 ID 重复" : "暂不支持当前设备"
            color: theme.muted; horizontalAlignment: Text.AlignHCenter; font.pixelSize: theme.smallSize
        }
    }
    Column {
        id: information
        x: theme.wide ? summary.width + theme.gap : 0
        y: theme.wide ? 0 : summary.height + theme.gap
        width: theme.wide ? view.width - x : view.width
        spacing: theme.wide ? 12 : 9

        Rectangle {
            width: parent.width; height: warning.implicitHeight + 18; radius: 9
            visible: warning.text.length > 0
            color: theme.accentTint
            Ink { x: 10; y: 10; width: theme.wide ? 15 : 13; kind: view.pending ? "clock" : "info" }
            Label {
                id: warning; x: theme.wide ? 34 : 29; y: 9; width: parent.width - x - 10
                wrapMode: Text.Wrap; color: theme.accentText; font.pixelSize: theme.smallSize
                text: view.entry.duplicate ? "发现重复 ID，请先检查插件目录" : view.canConfirmRemove ? "点击「确认卸载」后立即删除插件及其数据，无需重启；确认前可撤销。" :
                      view.pending ? (view.entry.restartRequired ? root.stateLabel(view.entry) + "，重启主程序后生效；此前可以撤销。" : "正在处理，无需重启主程序。") :
                      view.entry.marketSelf ? (view.entry.hasUpdate ? "从 GitHub Release 获取新版。重启应用后生效。" : "") :
                      view.entry.listed && !view.entry.compatible ? (!api || !api.deviceModel ? "请到设置选择当前机型" : "当前设备或 PenMods 版本不适用") : ""
            }
        }
        Column {
            width: parent.width; spacing: theme.wide ? 7 : 5
            Label { text: "关于插件"; color: theme.bright; font.weight: Font.Medium; font.pixelSize: theme.titleSize }
            Label {
                width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.35
                text: view.entry.description || view.entry.id || ""; color: theme.muted
            }
        }
        Rectangle {
            width: parent.width; height: facts.height + (theme.wide ? 22 : 18)
            radius: theme.radius; color: theme.surface
            Column {
                id: facts
                x: theme.wide ? 12 : 10; y: theme.wide ? 11 : 9
                width: parent.width - x * 2; spacing: theme.wide ? 8 : 6
                Label {
                    objectName: "plugin-author"
                    width: parent.width; wrapMode: Text.Wrap
                    text: "作者  " + (view.entry.author || "未注明作者")
                    font.pixelSize: theme.smallSize; color: theme.text
                }
                Label {
                    objectName: "plugin-date"
                    width: parent.width; visible: !!view.entry.date
                    text: view.entry.date ? "更新日期  " + view.entry.date : ""
                    font.pixelSize: theme.smallSize; color: theme.muted
                }
                Label {
                    objectName: "plugin-source"
                    width: parent.width; visible: !!view.entry.source; wrapMode: Text.WrapAnywhere
                    text: view.entry.source ? "来源  " + view.entry.source : ""
                    font.pixelSize: theme.smallSize; color: theme.muted
                }
                Row {
                    width: parent.width; spacing: 8
                    Ink { width: theme.wide ? 15 : 13; kind: "device"; ink: theme.muted; anchors.verticalCenter: parent.verticalCenter }
                    Label {
                        width: parent.width - (theme.wide ? 23 : 21); wrapMode: Text.Wrap
                        text: view.entry.modelsText || "本地插件"; font.pixelSize: theme.smallSize; color: theme.text
                    }
                }
                Label {
                    width: parent.width; visible: text.length > 0; wrapMode: Text.Wrap
                    font.pixelSize: theme.smallSize; color: theme.muted
                    text: (view.entry.size ? "安装包  " + (view.entry.size < 1048576 ? Math.ceil(view.entry.size / 1024) + " KiB" : (view.entry.size / 1048576).toFixed(1) + " MiB") : "") +
                          (view.entry.min_penmods ? (view.entry.size ? "   ·   " : "") + "PenMods ≥ " + view.entry.min_penmods : "")
                }
                Label {
                    width: parent.width; visible: !!view.entry.installed
                    text: "当前安装  v" + (view.entry.localVersion || view.entry.version || "未知")
                    font.pixelSize: theme.smallSize; color: theme.muted
                }
            }
        }
        Rectangle {
            objectName: "preserved-data"
            width: parent.width; height: preservedData.height + (theme.wide ? 24 : 20)
            radius: theme.radius; color: theme.surface
            visible: !view.entry.marketSelf && (!!view.entry.listed || view.entry.pending === "update")
            Column {
                id: preservedData
                x: theme.wide ? 12 : 10; y: x; width: parent.width - x * 2; spacing: theme.wide ? 8 : 6
                Row {
                    spacing: 7
                    Ink { width: theme.wide ? 17 : 14; kind: "save"; anchors.verticalCenter: parent.verticalCenter }
                    Label {
                        text: view.entry.pending === "update" ? "本次更新保留的数据" : "更新时保留的数据"
                        color: theme.bright; font.weight: Font.Medium
                    }
                }
                Label {
                    objectName: "preserved-paths"
                    width: parent.width; visible: view.preservePaths.length > 0
                    text: view.preservePaths.join("\n"); wrapMode: Text.WrapAnywhere; lineHeight: 1.35
                    font.pixelSize: theme.smallSize; color: theme.text
                }
                Label {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.35
                    text: view.preservePaths.length ? "路径相对于插件目录。仅在更新时保留，卸载仍会删除。" :
                          "未声明需要保留的文件或目录，更新时会替换插件目录中的内容。"
                    font.pixelSize: theme.smallSize; color: theme.muted
                }
            }
        }
        Rectangle {
            width: parent.width; height: notes.height + (theme.wide ? 24 : 20)
            radius: theme.radius; color: theme.surface; visible: !!view.entry.changelog
            Column {
                id: notes
                x: theme.wide ? 12 : 10; y: x; width: parent.width - x * 2; spacing: theme.wide ? 8 : 6
                Row {
                    spacing: 7
                    Ink { width: theme.wide ? 17 : 14; kind: "notes"; anchors.verticalCenter: parent.verticalCenter }
                    Label { text: "最近更新"; color: theme.bright; font.weight: Font.Medium }
                }
                Label { text: view.entry.changelog || ""; width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.35; color: theme.muted; font.pixelSize: theme.smallSize }
            }
        }
        Label {
            width: parent.width; text: view.entry.id || ""; wrapMode: Text.WrapAnywhere
            color: theme.subtle; font.pixelSize: theme.captionSize
        }
    }
}
