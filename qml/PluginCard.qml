import QtQuick 2.12

Rectangle {
    id: card
    property var entry: ({})
    property bool wide: false
    readonly property bool highlighted: !!entry.pending || (!!entry.hasUpdate && !!entry.compatible)
    signal opened(string id)
    objectName: "row-" + entry.id
    height: wide ? Math.max(152, models.y + models.height + 13) : 59
    radius: theme.radius
    color: hit.pressed ? theme.accentTint : theme.surface
    border.color: hit.pressed ? theme.accentLine : "transparent"
    scale: hit.pressed ? 0.978 : 1
    Behavior on color { ColorAnimation { duration: 95 } }
    Behavior on scale { NumberAnimation { duration: theme.fast; easing.type: Easing.OutCubic } }
    Accessible.role: Accessible.Button
    Accessible.name: (entry.name || entry.id || "") + "，" + root.stateLabel(entry) +
                     (entry.date ? "，更新日期 " + entry.date : "")
    Accessible.onPressAction: if (enabled) opened(entry.id)

    Badge { id: badge; x: wide ? 14 : 10; y: wide ? 14 : 12; width: wide ? 42 : 34; url: entry.iconUrl || "" }
    Label {
        id: titleLabel
        x: badge.x + badge.width + (wide ? 11 : 9); y: wide ? 12 : 8
        width: dateLabel.visible ? Math.max(0, dateLabel.x - x - 6) : parent.width - x - (wide ? 12 : 22)
        height: wide ? 24 : 20
        text: entry.name || entry.id || ""
        font.pixelSize: theme.titleSize; font.weight: Font.Medium; color: theme.bright
    }
    Label {
        x: titleLabel.x; y: wide ? 37 : 30
        width: Math.max(0, parent.width - x - 22)
        height: wide ? 18 : 17
        text: wide ? (entry.author || "未注明作者") :
              (card.highlighted || !entry.compatible ? root.stateLabel(entry) + " · " : "") + (entry.description || entry.author || entry.id || "")
        font.pixelSize: theme.smallSize; color: theme.muted
    }
    Label {
        id: dateLabel
        objectName: "date-" + card.entry.id
        anchors.right: parent.right; anchors.rightMargin: card.wide ? 14 : 22
        anchors.verticalCenter: titleLabel.verticalCenter
        text: card.entry.date || ""; visible: text.length > 0
        font.pixelSize: theme.smallSize; color: theme.muted
    }
    Label {
        id: description
        visible: wide
        x: 14; y: 70; width: parent.width - 28
        height: implicitHeight
        text: entry.description || entry.id || ""
        color: theme.muted; font.pixelSize: theme.smallSize
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
        lineHeight: 1.3
    }
    Item {
        id: models
        visible: wide
        x: 14; y: description.y + description.height + 13
        width: parent.width - 28; height: 23
        Chip {
            id: stateChip
            text: root.stateLabel(card.entry)
            kind: card.entry.pending ? "clock" : card.entry.installed && !card.entry.hasUpdate ? "check" : ""
            ink: card.highlighted ? theme.accentText : card.entry.installed ? theme.success : theme.muted
            tint: card.highlighted ? theme.accentTint : card.entry.installed ? theme.successTint : theme.raised
        }
        Label {
            x: stateChip.width + 8; height: parent.height; width: Math.max(0, parent.width - x - 17)
            text: card.entry.modelsText || "本地插件"
            color: theme.subtle; font.pixelSize: theme.captionSize
        }
        Ink { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; kind: "next"; width: 15; ink: theme.subtle }
    }
    Rectangle {
        visible: !wide && card.highlighted
        x: parent.width - 18; y: 12; width: 5; height: 5; radius: 2.5
        color: theme.accentText
    }
    Ink {
        visible: !wide; kind: "next"; ink: theme.subtle; width: 13
        x: parent.width - 19; anchors.verticalCenter: parent.verticalCenter
    }
    MouseArea {
        id: hit
        objectName: "open-" + card.entry.id
        anchors.fill: parent
        onClicked: card.opened(card.entry.id)
    }
}
