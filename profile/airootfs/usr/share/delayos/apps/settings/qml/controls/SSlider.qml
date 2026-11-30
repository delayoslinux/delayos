import QtQuick
import DelayUI
import DelaySys
import "."

// Slider: 284 px, 4 px track, accent fill, 18 px knob (dark ring, accent centre that grows on hover).
// Dragging never writes `value` (the page's binding stays): `shown` follows the pointer and is kept after
// the release until `value` changes (the page has the new state) or sync() is called.
Item {
    id: root
    property real from: 0
    property real to: 1
    property real value: 0.5
    property real stepSize: 0
    property bool live: true
    property bool _hasPend: false
    property real _pend: 0
    readonly property real shown: _hasPend ? _pend : value
    signal moved(real value)      // while dragging (if live)
    signal committed(real value)  // on release
    function sync() { _hasPend = false }
    onValueChanged: if (!ma.pressed) _hasPend = false
    implicitWidth: 284
    implicitHeight: 22
    opacity: enabled ? 1 : 0.45
    readonly property real pos: to > from || to < from ? Math.max(0, Math.min(1, (shown - from) / (to - from))) : 0
    readonly property int k: 18

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: 0; width: parent.width; height: 4; radius: 2
        color: Theme.sliderTrack
        Rectangle { width: Math.max(4, root.k / 2 + root.pos * (root.width - root.k)); height: parent.height; radius: 2; color: Theme.accent }
    }
    Rectangle {
        id: knob
        width: root.k; height: root.k; radius: root.k / 2
        anchors.verticalCenter: parent.verticalCenter
        x: root.pos * (root.width - root.k)
        color: Theme.dark ? "#23262F" : "#FFFFFF"
        border.width: 1
        border.color: Theme.dark ? Qt.rgba(0, 0, 0, 0.35) : Qt.rgba(0, 0, 0, 0.18)
        Rectangle {
            readonly property real d: ma.pressed ? 9 : ma.containsMouse ? 13 : 11
            anchors.centerIn: parent
            width: d; height: d; radius: d / 2
            color: Theme.accent
            Behavior on width { NumberAnimation { duration: (Theme.ms ? Theme.ms(90) : 90) } }
        }
    }
    // value bubble over the knob while dragging: fades and grows in from the knob (opacity / scale only)
    property var format: null        // function(value) -> text; default: the value (ranges of 10 or more) or %
    Rectangle {
        id: bubble
        width: Math.max(34, bubbleText.implicitWidth + 14)
        height: 22
        radius: height / 2
        x: knob.x + (root.k - width) / 2
        y: knob.y - height - 6
        z: 2
        color: Theme.dark ? "#ECEBEE" : "#1E2129"
        opacity: ma.pressed ? 1 : 0
        scale: ma.pressed ? 1 : 0.8
        transformOrigin: Item.Bottom
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.OutCubic } }
        Behavior on scale { NumberAnimation { duration: Theme.fastMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
        SText {
            id: bubbleText
            anchors.centerIn: parent
            text: root.format ? root.format(root.shown)
                : (Math.abs(root.to - root.from) >= 10 ? String(Math.round(root.shown)) : Math.round(root.pos * 100) + "%")
            font.pixelSize: 12
            font.weight: Font.DemiBold
            color: Theme.dark ? "#14161C" : "#F2F3F5"
        }
    }
    MouseArea {
        id: ma
        anchors.fill: parent
        anchors.margins: -4
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        function upd(mx) {
            var p = Math.max(0, Math.min(1, (mx - root.k / 2) / (root.width - root.k)))
            var v = root.from + p * (root.to - root.from)
            if (root.stepSize > 0) v = Math.round(v / root.stepSize) * root.stepSize
            root._pend = v; root._hasPend = true
            if (root.live) root.moved(v)
        }
        onPressed: (m) => upd(m.x - 4)
        onPositionChanged: (m) => { if (pressed) upd(m.x - 4) }
        onReleased: root.committed(root.shown)
        onWheel: (w) => {
            var st = root.stepSize > 0 ? root.stepSize : (root.to - root.from) / 20
            var lo = Math.min(root.from, root.to), hi = Math.max(root.from, root.to)
            var v = Math.max(lo, Math.min(hi, root.shown + (w.angleDelta.y > 0 ? st : -st)))
            root._pend = v; root._hasPend = true
            root.moved(v); root.committed(v)
        }
    }
}
