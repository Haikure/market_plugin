import QtQuick 2.12

Item {
    property bool active: false
    opacity: active ? 1 : 0
    visible: active || opacity > 0.001
    enabled: active
    Behavior on opacity { NumberAnimation { duration: 160 } }
    transform: Translate {
        x: active ? 0 : theme.pageShift
        Behavior on x { NumberAnimation { duration: theme.normal; easing.type: Easing.OutCubic } }
    }
}
