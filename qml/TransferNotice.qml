import QtQuick 2.12

Item {
    id: notice
    objectName: "transferNotice"
    property string message: ""
    property string failure: ""
    property string speed: ""
    property bool busy: false
    property real progress: -1
    property bool suspended: false
    property int duration: 4200
    property bool canCancel: false
    readonly property int capacity: busy ? 1 : 2
    readonly property int count: messages.count
    signal drained()
    signal cancelRequested()
    height: stack.height
    Behavior on y { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }

    function enqueue(text, failed) {
        if (text) messages.append({text: text, failed: !!failed})
    }
    function clear() {
        messages.clear()
    }
    function removeMessage(index) {
        messages.remove(index)
        if (!messages.count && !busy) drained()
    }

    ListModel { id: messages }
    Column {
        id: stack
        width: parent.width
        spacing: theme.gap
        move: Transition { NumberAnimation { properties: "y"; duration: theme.normal; easing.type: Easing.OutCubic } }
        Repeater {
            model: messages
            NoticeCard {
                width: stack.width
                active: index < notice.capacity
                suspended: notice.suspended
                message: model.text
                failure: model.failed ? model.text : ""
                duration: notice.duration
                onDismissed: notice.removeMessage(index)
            }
        }
        NoticeCard {
            id: transfer
            width: stack.width
            active: notice.busy
            suspended: notice.suspended
            busy: notice.busy
            message: notice.message
            failure: notice.failure
            progress: notice.progress
            speed: notice.speed
            canCancel: notice.canCancel
            onCancelRequested: notice.cancelRequested()
        }
    }
}
