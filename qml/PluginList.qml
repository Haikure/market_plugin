import QtQuick 2.12

Item {
    id: browser
    property var entries: []
    property bool wide: false
    property string status: ""
    readonly property int columns: wide ? 3 : 1
    signal opened(string id)

    function positionViewAtBeginning() {
        if (container.item) container.item.positionViewAtBeginning()
    }

    Loader {
        id: container
        anchors.fill: parent
        sourceComponent: browser.wide ? waterfall : compact
    }
    ScrollHint { view: container.item }
    Component {
        id: compact
        ListView {
            id: compactList
            objectName: "plugins"
            clip: true; spacing: theme.gap
            model: browser.entries
            boundsBehavior: Flickable.StopAtBounds
            header: Label {
                width: compactList.width
                text: browser.status; color: theme.muted; height: text ? 22 : 0
                font.pixelSize: theme.smallSize
            }
            delegate: PluginCard {
                width: compactList.width; entry: modelData
                onOpened: browser.opened(id)
            }
            footer: Item { height: 5; width: 1 }
        }
    }
    Component {
        id: waterfall
        Flickable {
            id: waterfallView
            objectName: "plugins"
            clip: true
            contentWidth: width
            contentHeight: heading.height + tiles.height + 6
            boundsBehavior: Flickable.StopAtBounds
            function positionViewAtBeginning() { contentY = 0 }

            Label {
                id: heading
                width: parent.width
                text: browser.status; color: theme.muted; height: text ? 27 : 0
                font.pixelSize: theme.smallSize
            }
            Item {
                id: tiles
                y: heading.height; width: waterfallView.width
                property real laidOutHeight: 0
                height: laidOutHeight
                onWidthChanged: Qt.callLater(reflow)

                function reflow() {
                    var heights = [0, 0, 0]
                    for (var i = 0; i < cards.count; ++i) {
                        var card = cards.itemAt(i)
                        if (!card) continue
                        var column = 0
                        for (var j = 1; j < browser.columns; ++j)
                            if (heights[j] < heights[column]) column = j
                        card.x = column * (card.width + theme.gap)
                        card.y = heights[column]
                        heights[column] += card.height + theme.gap
                    }
                    laidOutHeight = Math.max(0, Math.max.apply(null, heights) - theme.gap)
                }
                Repeater {
                    id: cards
                    model: browser.entries
                    onItemAdded: Qt.callLater(tiles.reflow)
                    onItemRemoved: Qt.callLater(tiles.reflow)
                    delegate: PluginCard {
                        wide: true; entry: modelData
                        width: Math.floor((tiles.width - (browser.columns - 1) * theme.gap) / browser.columns)
                        onHeightChanged: Qt.callLater(tiles.reflow)
                        onOpened: browser.opened(id)
                    }
                }
            }
        }
    }
}
