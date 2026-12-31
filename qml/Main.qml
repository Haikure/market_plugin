import QtQuick 2.12

Rectangle {
    id: shell
    objectName: "market-entry"
    width: parent && parent.width ? parent.width : 320
    height: parent && parent.height ? parent.height : 170
    color: theme.background
    focus: true
    property string pluginName: "插件市场"
    signal backButtonClicked()
    readonly property var api: typeof penMarket !== "undefined" ? penMarket : null
    readonly property string phase: api ? (api.selfPhase || "") : ""
    readonly property bool restartable: phase === "ready" || phase === "restart"
    readonly property bool supported: typeof mod !== "undefined" && !!mod && typeof mod.restartApplication === "function"
    readonly property bool restarting: supported && !!mod.applicationRestartPending
    readonly property bool showStatus: !page.active || page.status === Loader.Error
    onRestartableChanged: if (!restartable) restartDialog.open = false
    onRestartingChanged: if (restarting) restartDialog.open = false
    function leaveStatus() {
        if (restartDialog.open) restartDialog.open = false
        else shell.backButtonClicked()
    }
    Theme { id: theme; wide: shell.width >= 600 }
    Loader {
        id: page
        anchors.fill: parent
        active: !!shell.api && !shell.phase
        focus: !shell.showStatus
        source: shell.api && shell.api.marketPage ? shell.api.marketPage : Qt.resolvedUrl("MarketPage.qml")
    }
    Connections {
        target: page.item
        ignoreUnknownSignals: true
        function onBackButtonClicked() { shell.backButtonClicked() }
    }
    Tool {
        x: (theme.navigationWidth - width) / 2; y: theme.wide ? 8 : 4
        kind: "back"; label: "返回"; objectName: "statusBack"
        visible: shell.showStatus
        focus: visible
        Keys.onBackPressed: shell.leaveStatus()
        Keys.onEscapePressed: shell.leaveStatus()
        onClicked: shell.leaveStatus()
    }
    Column {
        visible: shell.showStatus
        anchors.verticalCenter: parent.verticalCenter
        x: (parent.width + theme.navigationWidth - width) / 2
        width: Math.min(parent.width - theme.navigationWidth - 2 * theme.margin, 440)
        spacing: theme.gap
        Label {
            width: parent.width; font.pixelSize: theme.headingSize; color: theme.bright
            text: shell.api && shell.api.selfTarget ? "更新插件市场 · v" + shell.api.selfTarget : "插件市场"
        }
        Label {
            width: parent.width; wrapMode: Text.Wrap; color: theme.muted
            text: !shell.api ? "市场服务未连接" : page.status === Loader.Error ? "市场页面加载失败" :
                  shell.restarting ? "应用正在重启" : shell.restartable && !shell.supported ? "请手动重启主程序" :
                  shell.api.error || shell.api.status || "正在检查市场状态"
        }
        Label {
            visible: shell.phase === "prepare" && !!shell.api && shell.api.progress >= 0
            text: visible ? Math.floor(shell.api.progress * 100) + "%  " + shell.api.downloadSpeed : ""
        }
        Row {
            spacing: theme.gap
            Action {
                objectName: "marketRestart"
                visible: shell.restartable && shell.supported; enabled: !shell.restarting
                primary: true; label: "重启应用"; kind: "restart"
                onClicked: {
                    restartDialog.pendingCount = shell.api.pendingRestartCount()
                    restartDialog.open = true
                }
            }
            Action {
                visible: shell.phase === "retry"
                primary: true; label: "重试"; onClicked: shell.api.retryMarketUpdate()
            }
            Action {
                visible: shell.phase === "retry" || shell.phase === "ready" || shell.phase === "failed" ||
                         (shell.phase === "prepare" && shell.api && shell.api.canCancel)
                enabled: !shell.restarting
                label: "撤销更新"; kind: "undo"; onClicked: shell.api.undoMarketUpdate()
            }
        }
    }
    ConfirmDialog {
        id: restartDialog
        operation: "restart"
        onCancelled: open = false
        onAccepted: {
            if (!open) return
            open = false
            if (shell.restartable && shell.supported && !shell.restarting) mod.restartApplication()
        }
    }
}
