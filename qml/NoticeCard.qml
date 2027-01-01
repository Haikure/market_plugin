import QtQuick 2.12

Item {
    id: notice
    objectName: "noticeCard"
    property string message: ""
    property string failure: ""
    property string speed: ""
    property bool busy: false
    property bool canCancel: false
    property real progress: -1
    property bool active: true
    property bool suspended: false
    property bool closing: false
    property int duration: 4200
    property real dragX: 0
    property real exitX: 0
    property real exitProgress: 0
    property real displayOpacity: active && !suspended && (busy || message.length > 0) ? 1 : 0
    readonly property bool open: active && !suspended && !closing && (busy || message.length > 0)
    readonly property bool indeterminate: busy && progress < 0
    readonly property int percentage: Math.floor(Math.max(0, Math.min(1, progress)) * 100)
    readonly property int padding: theme.wide ? 16 : 12
    readonly property int topInset: theme.wide ? 13 : 10
    signal dismissed()
    signal cancelRequested()
    height: busy ? (theme.wide ? 64 : 54) : Math.max(theme.wide ? 48 : 42, title.implicitHeight + topInset * 2)
    opacity: displayOpacity * (1 - exitProgress) * Math.max(0, 1 - Math.abs(dragX) / Math.max(1, width))
    visible: active && (open || closing || displayOpacity > 0.001)
    Behavior on displayOpacity { NumberAnimation { duration: 160 } }
    Behavior on height { NumberAnimation { duration: 160; easing.type: Easing.OutCubic } }

    function dismiss(swiped) {
        if (!open || busy) return
        returnToRest.stop()
        exitX = swiped ? Math.sign(dragX) * Math.max(width, Math.abs(dragX)) : dragX
        closing = true
        exitAnimation.start()
    }
    Timer {
        id: expiry
        objectName: "noticeExpiry"
        interval: notice.duration
        running: notice.open && !notice.busy && notice.opacity >= 1 && !gesture.pressed
        onTriggered: notice.dismiss()
    }
    NumberAnimation {
        id: exitAnimation
        target: notice; property: "exitProgress"; to: 1
        duration: 160; easing.type: Easing.OutQuad
        onFinished: notice.dismissed()
    }
    NumberAnimation {
        id: returnToRest
        target: notice; property: "dragX"; to: 0
        duration: theme.fast; easing.type: Easing.OutCubic
    }

    Item {
        x: notice.dragX + (notice.exitX - notice.dragX) * notice.exitProgress
        width: notice.width; height: notice.height + 8
        layer.enabled: notice.opacity > 0 && notice.opacity < 1
        Rectangle {
            x: 1; y: 6; width: parent.width - 2; height: notice.height + 2
            radius: theme.wide ? 18 : 14; color: "#18000000"
        }
        Rectangle {
            x: 2; y: 4; width: parent.width - 4; height: notice.height
            radius: theme.wide ? 17 : 13; color: "#40000000"
        }
        Rectangle {
            width: parent.width; height: notice.height
            radius: theme.wide ? 16 : 12
            color: notice.failure ? theme.dangerTint : theme.raised
            border.color: notice.failure ? "#69404B" : "#3A3C45"
            MouseArea { anchors.fill: parent; enabled: notice.busy }
            Action {
                id: cancelButton
                objectName: "cancelOperation"
                anchors.right: parent.right; anchors.rightMargin: notice.padding
                anchors.verticalCenter: parent.verticalCenter
                width: theme.wide ? 60 : 42
                visible: notice.busy && notice.canCancel
                label: "取消"; selected: true
                onClicked: notice.cancelRequested()
            }
            Ink {
                x: notice.padding; y: header.y + (header.height - height) / 2
                width: theme.wide ? 18 : 15
                kind: notice.failure ? "info" : notice.busy ? "download" : "check"
                ink: notice.failure ? theme.danger : notice.busy ? theme.text : theme.success
            }
            Item {
                id: header
                x: notice.padding + (theme.wide ? 27 : 23)
                y: notice.busy ? notice.topInset : (parent.height - height) / 2
                width: (cancelButton.visible ? cancelButton.x - theme.gap : parent.width - notice.padding) - x
                height: notice.busy ? (theme.wide ? 21 : 18) : title.implicitHeight
                Row {
                    id: meta
                    anchors.right: parent.right
                    height: parent.height; spacing: theme.wide ? 12 : 8
                    visible: notice.busy && !notice.indeterminate
                    Label {
                        text: notice.speed || "0 B/s"
                        height: meta.height; color: theme.muted; font.pixelSize: theme.captionSize
                    }
                    Label {
                        id: percentageText
                        objectName: "progressPercentage"
                        width: Math.ceil(percentageMetrics.advanceWidth); height: meta.height
                        text: notice.percentage + "%"
                        horizontalAlignment: Text.AlignRight
                        color: theme.progressIndicator; font.pixelSize: theme.smallSize; font.weight: Font.Medium
                        TextMetrics { id: percentageMetrics; text: "100%"; font: percentageText.font }
                    }
                }
                Label {
                    id: title
                    width: Math.max(0, meta.visible ? meta.x - (theme.wide ? 14 : 8) : parent.width)
                    height: header.height
                    text: notice.message || "正在准备"
                    color: theme.bright; font.pixelSize: theme.smallSize; font.weight: Font.Medium
                    wrapMode: notice.busy ? Text.NoWrap : Text.WrapAnywhere
                    maximumLineCount: notice.busy ? 1 : 2
                }
            }
            ProgressTrack {
                x: notice.padding; y: parent.height - height - (theme.wide ? 15 : 12)
                width: header.x + header.width - x; height: 4
                visible: notice.busy
                progress: notice.progress; running: notice.busy
            }
        }
    }
    MouseArea {
        id: gesture
        anchors.fill: parent
        enabled: notice.open && !notice.busy
        preventStealing: true
        property real startX: 0
        property real startY: 0
        property real startOffset: 0
        property bool moved: false
        function updateDrag(pointerX, pointerY) {
            var dx = pointerX - startX
            var dy = pointerY - startY
            if (Math.max(Math.abs(dx), Math.abs(dy)) > 8) moved = true
            if (moved) notice.dragX = Math.abs(dx) > Math.abs(dy) ? startOffset + dx : 0
        }
        onPressed: {
            returnToRest.stop()
            startX = mouse.x; startY = mouse.y
            startOffset = notice.dragX; moved = false
        }
        onPositionChanged: if (pressed) updateDrag(mouse.x, mouse.y)
        onReleased: {
            updateDrag(mouse.x, mouse.y)
            if (moved && Math.abs(notice.dragX) >= 36) notice.dismiss(true)
            else if (notice.dragX !== 0) returnToRest.start()
        }
        onCanceled: if (!notice.closing) returnToRest.start()
        onClicked: if (!moved && !notice.busy) notice.dismiss()
    }
}
