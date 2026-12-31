import QtQuick 2.12

Item {
    id: track
    objectName: "progressTrack"
    property real progress: -1
    property bool running: false
    property color ink: theme.progressIndicator
    property color rail: theme.progressTrack
    readonly property bool indeterminate: running && progress < 0
    readonly property real gap: 4
    property real displayed: Math.max(0, Math.min(1, progress))
    property real firstHead: 0
    property real firstTail: 0
    property real secondHead: 0
    property real secondTail: 0
    property real thirdHead: 0
    property real thirdTail: 0
    readonly property bool firstVisible: indeterminate ? firstHead > firstTail : displayed > 0
    readonly property bool secondVisible: indeterminate && secondHead > secondTail
    readonly property bool thirdVisible: indeterminate && thirdHead > thirdTail
    readonly property bool hasIndicator: firstVisible || secondVisible || thirdVisible
    readonly property bool hasOverlap: firstVisible && secondVisible || secondVisible && thirdVisible
    // The first segment has left before the third starts, so at most two overlap.
    readonly property real frontStart: width * (firstVisible ? (indeterminate ? firstTail : 0) : secondVisible ? secondTail : thirdTail)
    readonly property real frontEnd: width * (firstVisible ? (indeterminate ? firstHead : displayed) : secondVisible ? secondHead : thirdHead)
    readonly property real backStart: thirdVisible ? width * thirdTail : secondVisible ? width * secondTail : frontStart
    readonly property real backEnd: thirdVisible ? width * thirdHead : secondVisible ? width * secondHead : frontEnd
    implicitHeight: 4

    Behavior on displayed {
        enabled: !track.indeterminate
        NumberAnimation { duration: 180; easing.type: Easing.Linear }
    }

    Rectangle {
        width: track.hasIndicator ? Math.max(0, track.backStart - track.gap) : track.width
        height: track.height; radius: height / 2; color: track.rail; antialiasing: true
    }
    Rectangle {
        x: track.backEnd + track.gap
        width: track.hasOverlap ? Math.max(0, track.frontStart - track.gap - x) : 0
        height: track.height; radius: height / 2; color: track.rail; antialiasing: true
    }
    Rectangle {
        x: track.hasIndicator ? Math.min(track.width, track.frontEnd + track.gap) : track.width
        width: Math.max(0, track.width - x)
        height: track.height; radius: height / 2; color: track.rail; antialiasing: true
    }
    Rectangle {
        objectName: "progressStop"
        width: Math.min(4, track.height); height: width; radius: width / 2
        x: track.width - width; y: (track.height - height) / 2
        visible: !track.indeterminate && track.width >= width
        color: track.ink; antialiasing: true
    }
    Rectangle {
        objectName: "progressFill"
        visible: track.firstVisible
        x: track.indeterminate ? track.firstTail * track.width : 0
        width: Math.max(0, track.width * (track.indeterminate ? track.firstHead - track.firstTail : track.displayed))
        height: track.height; radius: height / 2; color: track.ink; antialiasing: true
    }
    Rectangle {
        visible: track.secondVisible
        x: track.secondTail * track.width
        width: Math.max(0, track.width * (track.secondHead - track.secondTail))
        height: track.height; radius: height / 2; color: track.ink; antialiasing: true
    }
    Rectangle {
        visible: track.thirdVisible
        x: track.thirdTail * track.width
        width: Math.max(0, track.width * (track.thirdHead - track.thirdTail))
        height: track.height; radius: height / 2; color: track.ink; antialiasing: true
    }

    // A faster third segment finishes the chase, followed by a quiet interval.
    SequentialAnimation {
        running: track.indeterminate && track.visible
        loops: Animation.Infinite
        PropertyAction { target: track; property: "firstHead"; value: 0 }
        PropertyAction { target: track; property: "firstTail"; value: 0 }
        PropertyAction { target: track; property: "secondHead"; value: 0 }
        PropertyAction { target: track; property: "secondTail"; value: 0 }
        PropertyAction { target: track; property: "thirdHead"; value: 0 }
        PropertyAction { target: track; property: "thirdTail"; value: 0 }
        ParallelAnimation {
            SequentialAnimation {
                NumberAnimation {
                    target: track; property: "firstHead"; from: 0; to: 1; duration: 750
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.2, 0, 0.8, 1, 1, 1]
                }
                PauseAnimation { duration: 1050 }
            }
            SequentialAnimation {
                PauseAnimation { duration: 333 }
                NumberAnimation {
                    target: track; property: "firstTail"; from: 0; to: 1; duration: 850
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.4, 0, 1, 1, 1, 1]
                }
                PauseAnimation { duration: 617 }
            }
            SequentialAnimation {
                PauseAnimation { duration: 1000 }
                NumberAnimation {
                    target: track; property: "secondHead"; from: 0; to: 1; duration: 567
                    easing.type: Easing.Bezier; easing.bezierCurve: [0, 0, 0.65, 1, 1, 1]
                }
                PauseAnimation { duration: 233 }
            }
            SequentialAnimation {
                PauseAnimation { duration: 1267 }
                NumberAnimation {
                    target: track; property: "secondTail"; from: 0; to: 1; duration: 533
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.1, 0, 0.45, 1, 1, 1]
                }
            }
            SequentialAnimation {
                PauseAnimation { duration: 1700 }
                NumberAnimation {
                    target: track; property: "thirdHead"; from: 0; to: 1; duration: 360
                    easing.type: Easing.Bezier; easing.bezierCurve: [0, 0, 0.65, 1, 1, 1]
                }
            }
            SequentialAnimation {
                PauseAnimation { duration: 1870 }
                NumberAnimation {
                    target: track; property: "thirdTail"; from: 0; to: 1; duration: 330
                    easing.type: Easing.Bezier; easing.bezierCurve: [0.1, 0, 0.45, 1, 1, 1]
                }
            }
        }
        PauseAnimation { duration: 600 }
        onStopped: {
            track.firstHead = 0; track.firstTail = 0
            track.secondHead = 0; track.secondTail = 0
            track.thirdHead = 0; track.thirdTail = 0
        }
    }
}
