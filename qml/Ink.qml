import QtQuick 2.12
import "Icons.js" as Icons

Image {
    id: glyph
    property string kind: "plugin"
    property color ink: "#8BB0D6"
    property bool spinning: false
    property real baseRotation: 0
    property real arcHead: 0
    property real arcTail: 0
    property int spinCycle: 0
    readonly property bool arcIcon: spinning || kind === "loading"
    readonly property real arcSweep: Math.max(10, arcHead - arcTail)
    width: 20
    height: width
    smooth: true
    antialiasing: true
    source: arcIcon ? "" : Icons.source(kind, ink)
    sourceSize: Qt.size(Math.max(1, Math.ceil(width * 2)), Math.max(1, Math.ceil(height * 2)))
    rotation: spinning ? (spinCycle * 216 + baseRotation + arcTail) % 360 : 0

    Loader {
        anchors.fill: parent
        active: glyph.arcIcon
        sourceComponent: Component {
            Canvas {
                id: arc
                anchors.fill: parent
                rotation: -90
                antialiasing: true
                property real sweep: glyph.arcSweep
                property color ink: glyph.ink
                onSweepChanged: requestPaint()
                onInkChanged: requestPaint()
                onWidthChanged: requestPaint()
                onHeightChanged: requestPaint()
                onAvailableChanged: if (available) requestPaint()
                onVisibleChanged: if (visible) requestPaint()
                onPaint: {
                    var ctx = getContext("2d")
                    ctx.clearRect(0, 0, width, height)
                    if (width <= 0 || height <= 0) return
                    ctx.beginPath()
                    ctx.lineWidth = width / 12
                    ctx.lineCap = "round"
                    ctx.strokeStyle = ink
                    ctx.arc(width / 2, height / 2, width * 3 / 8, 0, sweep * Math.PI / 180, false)
                    ctx.stroke()
                }
            }
        }
    }
    // Match video_plugin's leading-head / catching-tail circular motion.
    SequentialAnimation {
        running: glyph.spinning && glyph.visible
        loops: Animation.Infinite
        PropertyAction { target: glyph; property: "arcHead"; value: 0 }
        PropertyAction { target: glyph; property: "arcTail"; value: 0 }
        ParallelAnimation {
            NumberAnimation { target: glyph; property: "baseRotation"; from: 0; to: 286; duration: 1332 }
            SequentialAnimation {
                NumberAnimation {
                    target: glyph; property: "arcHead"; from: 0; to: 290; duration: 666
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.4, 0, 0.2, 1, 1, 1]
                }
                NumberAnimation {
                    target: glyph; property: "arcTail"; from: 0; to: 290; duration: 666
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.4, 0, 0.2, 1, 1, 1]
                }
            }
        }
        ScriptAction { script: glyph.spinCycle = (glyph.spinCycle + 1) % 5 }
        onStopped: { glyph.spinCycle = 0; glyph.baseRotation = 0; glyph.arcHead = 0; glyph.arcTail = 0 }
    }
}
