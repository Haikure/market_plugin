import QtQuick 2.12
import "DiscoverySort.js" as DiscoverySort

Rectangle {
    id: root
    objectName: "PenModsMarket"
    width: parent && parent.width ? parent.width : 320
    height: parent && parent.height ? parent.height : 170
    color: theme.background
    clip: true
    focus: true
    property string pluginName: "插件市场"
    signal backButtonClicked()
    readonly property bool wide: width >= 600
    Theme { id: theme; wide: root.wide }
    property var api: typeof penMarket === "undefined" ? null : penMarket
    property string listPage: "shop"
    property bool settingsOpen: false
    readonly property string page: settingsOpen ? "settings" : listPage
    property string selected: ""
    property string confirmation: ""
    property var keyboard: null
    property bool searchOpen: false
    readonly property bool working: !!api && api.busy
    readonly property bool restartSupported: typeof mod !== "undefined" && !!mod && typeof mod.restartApplication === "function"
    readonly property bool restarting: restartSupported && !!mod.applicationRestartPending
    enabled: !restarting
    onRestartingChanged: if (restarting) confirmation = ""
    readonly property var entries: api ? api.entries : []
    readonly property var item: {
        for (var i = 0; i < entries.length; ++i)
            if (entries[i].id === selected) return entries[i]
        return null
    }
    readonly property var pageEntries: {
        if (listPage === "shop") {
            var listed = entries.filter(function(e) { return e.listed })
            return DiscoverySort.sorted(listed, api ? api.discoverySort : DiscoverySort.defaultMode)
        }
        return entries.filter(function(e) { return e.installed })
    }
    readonly property var filtered: {
        var text = filter.value.toLowerCase().trim()
        if (!text) return pageEntries
        return pageEntries.filter(function(e) {
            return [e.name, e.id, e.author, e.source, e.description, e.modelsText, e.keywords].join(" ").toLowerCase().indexOf(text) >= 0
        })
    }
    readonly property bool detail: !!item && page !== "settings"
    readonly property bool browsing: !detail && page !== "settings"
    readonly property int updates: entries.filter(function(e) { return e.hasUpdate && e.compatible && !e.pending }).length
    readonly property int pendingCount: entries.filter(function(e) { return !!e.pending }).length
    readonly property int restartCount: entries.filter(function(e) { return !!e.pending && !!e.restartRequired }).length
    readonly property string message: !api ? "请在 PenMods 中启用插件市场" : api.error || api.status
    property var noticeApi: undefined
    Connections {
        target: root.api
        ignoreUnknownSignals: true
        function onNotificationRequested(message, failure) { notice.enqueue(message, failure) }
    }
    onConfirmationChanged: if (confirmation) confirmationSheet.operation = confirmation
    // Loading this page is driven by the service's update phase. Refresh on the next event turn.
    function initializePage() { updateDevice(); restoreNotice(); if (api) api.refreshCatalog() }
    Component.onCompleted: Qt.callLater(initializePage)
    onWidthChanged: Qt.callLater(updateDevice)
    onHeightChanged: Qt.callLater(updateDevice)
    onApiChanged: { Qt.callLater(updateDevice); Qt.callLater(restoreNotice) }
    onItemChanged: if (!item && confirmation !== "restart") confirmation = ""
    Keys.onEscapePressed: back()
    Keys.onBackPressed: back()

    function updateDevice() {
        if (api && typeof api.detectDevice === "function")
            api.detectDevice(Math.round(width), Math.round(height))
    }

    function restoreNotice() {
        if (noticeApi === api) return
        noticeApi = api
        notice.clear()
        if (!working && message) notice.enqueue(message, !!api && !!api.error)
    }

    function closeInput() {
        if (!keyboard) return
        var kb = keyboard
        keyboard = null
        if (typeof keyBoard !== "undefined") keyBoard.inputPageShowing = false
        else if (typeof qmlGlobal !== "undefined" && "inputPageShowing" in qmlGlobal) qmlGlobal.inputPageShowing = false
        if (typeof kb.todoDestroy === "function") kb.todoDestroy()
        else kb.destroy()
    }
    Component.onDestruction: closeInput()
    function edit(field, placeholder) {
        if (keyboard) return
        var c = Qt.createComponent("qrc:/qml/YInputPage.qml")
        if (c.status !== Component.Ready) c = Qt.createComponent("qrc:/qml/input/YInputPage.qml")
        var kb = c.status === Component.Ready ? c.createObject(root, {z: 100}) : null
        if (!kb) { field.forceActiveFocus(); Qt.inputMethod.show(); return }
        keyboard = kb
        if ("placeHolderText" in kb) kb.placeHolderText = placeholder
        kb.inputFinished.connect(function(value) { field.text = value; root.closeInput() })
        kb.backButtonClicked.connect(root.closeInput)
        kb.show()
        if (typeof kb.enterText === "function") kb.enterText(field.text)
        else if (typeof kb.resetInput === "function") kb.resetInput(field.text)
        if (typeof keyBoard !== "undefined") keyBoard.inputPageShowing = true
        else if (typeof qmlGlobal !== "undefined" && "inputPageShowing" in qmlGlobal) qmlGlobal.inputPageShowing = true
    }
    function navigate(to) {
        closeInput()
        root.forceActiveFocus()
        confirmation = ""
        if (to === "settings") {
            settings.reset()
            settingsOpen = true
        } else {
            listPage = to
            filter.value = ""
            list.positionViewAtBeginning()
            settingsOpen = false
        }
        selected = ""
        searchOpen = false
    }
    function back() {
        if (keyboard) closeInput()
        else if (confirmation) confirmation = ""
        else if (selected) selected = ""
        else if (searchOpen && !wide) { searchOpen = false; filter.value = ""; root.forceActiveFocus() }
        else if (page !== "shop") navigate("shop")
        else backButtonClicked()
    }
    function stateLabel(e) {
        if (e.duplicate) return "ID 重复"
        if (e.pending === "remove") return "待卸载"
        if (e.pending) return "待更新"
        if (!e.listed) return "本地"
        if (!e.compatible) return "不适用"
        if (e.hasUpdate) return "可更新"
        return e.installed ? "已安装" : e.version || "未安装"
    }

    Tool {
        x: (theme.navigationWidth - width) / 2; y: wide ? 8 : 4
        kind: "back"; label: "返回"; objectName: "back"
        onClicked: root.back()
    }
    Rectangle {
        x: theme.navigationWidth - (wide ? 7 : 3); y: 12
        width: 1; height: root.height - 24; color: theme.surface
    }
    Flickable {
        id: dock
        x: 4; y: root.wide ? 62 : 44
        width: theme.navigationWidth - 12; height: root.height - y - 5
        contentHeight: nav.height
        clip: true; boundsBehavior: Flickable.StopAtBounds
        Rectangle {
            x: 0; y: (root.page === "shop" ? 0 : root.page === "installed" ? 1 : 2) * ((root.wide ? 54 : 36) + nav.spacing) + (root.wide ? 17 : 10)
            width: 2; height: root.wide ? 22 : 16; radius: 1; color: theme.accentText
            Behavior on y { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
        }
        Column {
            id: nav
            x: 3; width: parent.width - 3; spacing: root.wide ? 5 : 3
            Tool {
                width: parent.width; height: root.wide ? 54 : 36
                kind: "store"; label: "发现"; objectName: "shop"; caption: root.wide
                active: page === "shop"; onClicked: navigate("shop")
            }
            Tool {
                width: parent.width; height: root.wide ? 54 : 36
                kind: "installed"; label: "已安装"; objectName: "installed"; caption: root.wide
                active: page === kind; onClicked: navigate(kind)
                Rectangle {
                    x: parent.width - 10; y: 7; width: 5; height: 5; radius: 2.5; color: theme.accentText
                    visible: root.updates > 0 || root.pendingCount > 0
                    border.width: 1; border.color: theme.background
                }
            }
            Tool {
                width: parent.width; height: root.wide ? 54 : 36
                kind: "settings"; label: "设置"; objectName: "settings"; caption: root.wide
                active: page === kind; onClicked: navigate(kind)
            }
        }
    }
    Item {
        id: pane
        anchors { left: parent.left; leftMargin: theme.navigationWidth; right: parent.right; rightMargin: theme.margin; top: parent.top; bottom: parent.bottom; bottomMargin: 6 }
        Item {
            id: header
            width: parent.width
            height: theme.headerHeight + (root.browsing && !root.wide && root.searchOpen ? theme.controlHeight + 6 : 0)
            Behavior on height { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
            Label {
                id: pageTitle
                x: 1; y: root.wide ? 6 : 3; height: root.wide ? 26 : 28
                width: Math.min(implicitWidth, header.width - (root.browsing ? (root.wide ? 380 : 78) : 16))
                text: root.detail ? "插件详情" : page === "settings" ? "设置" : page === "installed" ? "我的插件" : "发现插件"
                font.pixelSize: theme.headingSize; font.weight: Font.Medium; color: theme.bright
            }
            Chip {
                x: pageTitle.x + pageTitle.width + (root.wide ? 10 : 6); y: root.wide ? 10 : 8
                visible: root.browsing && (!restart.visible || x + width + 4 <= restart.x)
                text: root.filtered.length.toString(); ink: theme.muted; tint: theme.surface
            }
            Label {
                x: 1; y: 33; height: 16; visible: root.wide
                width: (restart.visible ? restart.x : header.width) - theme.gap
                font.pixelSize: theme.captionSize; color: theme.muted
                text: root.detail ? "版本、兼容性与更新说明" : page === "settings" ? "发现页排序、下载代理与机型" :
                      page === "installed" ? (root.restartCount ? root.restartCount + " 项更改将在重启主程序后生效" : root.pendingCount ? root.pendingCount + " 项操作待确认" : root.updates ? root.updates + " 个插件有新版本" : "让顺手的工具，随时在身边") :
                      "为你的词典笔，发现更多可能"
            }
            Field {
                id: filter
                x: root.wide ? parent.width - width - theme.toolSize - 6 : 0
                y: root.wide ? 9 : theme.headerHeight + 1
                width: root.wide ? Math.min(278, parent.width * 0.41) : parent.width
                visible: root.browsing && (root.wide || root.searchOpen)
                search: true
                placeholder: listPage === "shop" ? "搜索插件、作者或机型" : "搜索已安装插件"
                onValueChanged: list.positionViewAtBeginning()
            }
            Tool {
                id: searchButton
                visible: root.browsing && !root.wide
                x: parent.width - width * 2; y: 1
                kind: root.searchOpen ? "clear" : "search"; label: root.searchOpen ? "收起搜索" : "搜索"
                active: root.searchOpen
                onClicked: { root.searchOpen = !root.searchOpen; if (!root.searchOpen) { filter.value = ""; root.forceActiveFocus() } }
            }
            Tool {
                objectName: "refresh"; visible: root.browsing
                x: parent.width - width; y: root.wide ? 6 : 1
                label: "刷新"; kind: "refresh"; enabled: !!api && !api.catalogBusy
                spinning: !!api && api.catalogBusy; onClicked: api.refreshCatalog()
            }
            Chip {
                visible: !root.browsing && root.wide
                anchors.right: parent.right; y: 15; kind: "device"
                anchors.rightMargin: restart.visible ? restart.width + theme.gap : 0
                text: api && api.deviceModel ? api.deviceModel : "自动识别"
                ink: theme.muted; tint: theme.surface
            }
            Action {
                id: restart
                objectName: "restart"
                visible: root.restartSupported && !!api && (root.page === "settings" || root.restartCount > 0 || root.restarting)
                enabled: !root.working && !root.restarting
                width: root.wide ? 112 : 86
                anchors.right: !root.browsing ? parent.right : root.wide ? filter.left : searchButton.left
                anchors.rightMargin: !root.browsing ? 0 : root.wide ? theme.gap : 4
                y: Math.floor((theme.headerHeight - height) / 2)
                primary: root.restartCount > 0
                busy: root.restarting
                kind: "restart"
                label: root.restarting ? "重启中" : root.restartCount ? "立即重启" : "重启应用"
                onClicked: {
                    root.forceActiveFocus()
                    root.confirmation = "restart"
                }
            }
        }
        Item {
            id: content
            anchors { top: header.bottom; bottom: parent.bottom; left: parent.left; right: parent.right }
            clip: true
            PageSurface {
                anchors.fill: parent; active: root.browsing
                PluginList {
                    id: list
                    anchors.fill: parent
                    wide: root.wide; entries: root.filtered
                    status: api && api.catalogStatus && !filter.value && filtered.length ? api.catalogStatus : ""
                    onOpened: { root.closeInput(); selected = id; details.contentY = 0 }
                }
                Column {
                    anchors.centerIn: parent; width: parent.width
                    visible: !filtered.length; spacing: root.wide ? 10 : 6
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: root.wide ? 50 : 34; height: width; radius: root.wide ? 16 : 11; color: theme.surface
                        Ink {
                            anchors.centerIn: parent; width: root.wide ? 25 : 19
                            kind: filter.value ? "search" : listPage === "shop" ? "store" : "installed"
                            spinning: !filter.value && listPage === "shop" && !!api && api.catalogBusy
                        }
                    }
                    Label {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; color: theme.text
                        text: filter.value ? "没有找到匹配的插件" : !api ? "市场尚未连接" : listPage === "installed" ? "这里还没有插件" :
                              api.catalogBusy ? "正在发现好用的插件…" : "暂时没有可用的插件"
                    }
                    Label {
                        width: parent.width; horizontalAlignment: Text.AlignHCenter; color: theme.muted; font.pixelSize: theme.smallSize
                        text: filter.value ? "换个关键词，再试试看" : listPage === "installed" ? "到发现页，挑一个喜欢的工具" : "联网后，点击右上角刷新"
                    }
                }
            }
            PageSurface { anchors.fill: parent; active: root.detail
                Details { id: details; anchors.fill: parent; entry: root.item || ({}) }
                ScrollHint { view: details }
            }
            PageSurface { anchors.fill: parent; active: page === "settings"
                Settings { id: settings; anchors.fill: parent }
                ScrollHint { view: settings }
            }
        }
    }
    TransferNotice {
        id: notice
        z: 20
        width: Math.max(0, Math.min(root.width - theme.navigationWidth - theme.margin * 2, root.wide ? 560 : root.width))
        x: theme.navigationWidth + (root.width - theme.navigationWidth - width) / 2
        y: root.height - height - (root.wide ? 14 : 10)
        message: root.message
        failure: api ? api.error : ""
        busy: root.working
        canCancel: !!api && !!api.canCancel
        onCancelRequested: api.cancelOperation()
        suspended: !root.visible || root.confirmation !== "" || !!root.keyboard
        progress: api ? api.progress : -1
        speed: api ? api.downloadSpeed : ""
        onDrained: if (api && !root.working) api.dismiss()
    }
    ConfirmDialog {
        id: confirmationSheet
        open: root.confirmation !== ""
        plugin: root.item ? root.item.name : ""
        marketSelf: !!root.item && !!root.item.marketSelf
        qmlOnly: !!root.item && !!root.item.qmlOnly
        pendingCount: root.restartCount
        onCancelled: root.confirmation = ""
        onAccepted: {
            var op = root.confirmation
            root.confirmation = ""
            if (!api || root.working || root.restarting) return
            if (op === "restart") {
                // PenMods reports refusals and clears applicationRestartPending on failure.
                if (root.restartSupported && mod.restartApplication()) api.dismiss()
                return
            }
            if (!root.item) return
            if (op === "remove") api.markUninstall(selected)
            else if (op === "install" || op === "update") api.installPlugin(selected, root.item.version)
        }
    }
}
