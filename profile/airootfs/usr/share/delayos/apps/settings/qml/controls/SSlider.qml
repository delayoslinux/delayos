// 하는 일: 설정 앱 전용 밀기 막대(슬라이더)예요. 끄는 동안 moved, 놓으면 committed 신호를 보내요.
// 부르는 곳: 설정 페이지 Display, KeyMapping, Mouse, Sound (qml/pages/).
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
    // 끌어도 value는 직접 안 바꿔요. 손잡이는 _pend(끈 자리)를 보여 주고, 진짜 값은 페이지가 바꿔요.
    function sync() { _hasPend = false }
    // after a drag: the backend's answers to earlier writes are ignored until it reports the value that was
    // let go (or 600 ms passed), so the knob does not jump back to a stale position
    onValueChanged: if (!ma.pressed && _hasPend && Math.abs(value - _pend) <= Math.max(stepSize, Math.abs(to - from) * 0.011)) _hasPend = false
    Timer { id: settle; interval: 600; onTriggered: if (!ma.pressed) root._hasPend = false }
    implicitWidth: 284
    implicitHeight: 22
    opacity: enabled ? 1 : 0.45
    readonly property real pos: to > from || to < from ? Math.max(0, Math.min(1, (shown - from) / (to - from))) : 0
    readonly property int k: 18
    // keyboard: Tab / ↑ ↓ reach it, ← → a step (5 % without a step size), Page Up/Down 4 steps, Home / End
    // (the same path as the wheel: local value at once, backend write throttled, commit 200 ms after the last key)
    activeFocusOnTab: true
    readonly property real focusRadius: k / 2
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    function nudge(n, edge) {
        var st = root.stepSize > 0 ? root.stepSize : (root.to - root.from) / 20
        var lo = Math.min(root.from, root.to), hi = Math.max(root.from, root.to)
        var v = edge < 0 ? lo : edge > 0 ? hi : Math.max(lo, Math.min(hi, root.shown + n * st))
        root._pend = v; root._hasPend = true
        root._emit(); wheelDone.restart(); settle.restart()
    }
    Keys.onPressed: (e) => {
        var k = e.key
        if (k === Qt.Key_Left || k === Qt.Key_Right) root.nudge(k === Qt.Key_Right ? 1 : -1, 0)
        else if (k === Qt.Key_PageUp || k === Qt.Key_PageDown) root.nudge(k === Qt.Key_PageUp ? 4 : -4, 0)
        else if (k === Qt.Key_Home || k === Qt.Key_End) root.nudge(0, k === Qt.Key_End ? 1 : -1)
        else if (k === Qt.Key_Up || k === Qt.Key_Down) Theme.focusStep(root, k === Qt.Key_Down)
        else return
        e.accepted = true
    }    // The knob and fill follow the pointer from the local value (`shown`); the page's `moved` handler (a backend
    // write) gets at most one call per 30 ms with the newest value, the last one always on release: a fast drag
    // no longer queues dozens of stale writes in the backend pool.
    property real _lastSent: NaN
    // 주의(성능): 이걸 바꾸면 느려져요 — 끄는 동안 30ms에 한 번만 알려요. 움직일 때마다 알리면 뒷단에 쓰기 요청이 수십 개 쌓여요.
    function _emit() {
        if (tick.running) return
        if (root._pend !== root._lastSent) { root._lastSent = root._pend; root.moved(root._pend) }
        tick.start()
    }
    Timer { id: tick; interval: 30; onTriggered: if (root._pend !== root._lastSent) { root._lastSent = root._pend; root.moved(root._pend) } }
    Timer { id: wheelDone; interval: 200; onTriggered: root.committed(root.shown) }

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
            Behavior on width { enabled: !ma.pressed; NumberAnimation { duration: (Theme.ms ? Theme.ms(90) : 90) } }
        }
    }
    // value bubble over the knob while the pointer is down
    property var format: null        // function(value) -> text; default: the value (ranges of 10 or more) or %
    Rectangle {
        id: bubble
        width: Math.max(34, bubbleText.implicitWidth + 14)
        height: 22
        radius: height / 2
        x: knob.x + (root.k - width) / 2
        y: knob.y - height - 6
        z: 2
        color: Theme.dark ? "#E4E4E8" : "#2D2D31"
        visible: ma.pressed               // on and off at once: nothing animates while dragging
        SText {
            id: bubbleText
            anchors.centerIn: parent
            text: root.format ? root.format(root.shown)
                : (Math.abs(root.to - root.from) >= 10 ? String(Math.round(root.shown)) : Math.round(root.pos * 100) + "%")
            font.pixelSize: 12
            font.weight: Font.DemiBold
            color: Theme.dark ? "#14161C" : "#F7F7F8"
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
            if (root.live) root._emit()
        }
        onPressed: (m) => upd(m.x - 4)
        onPositionChanged: (m) => { if (pressed) upd(m.x - 4) }
        onReleased: { tick.stop(); root._emit(); root.committed(root.shown); settle.restart() }
        onWheel: (w) => {
            var st = root.stepSize > 0 ? root.stepSize : (root.to - root.from) / 20
            var lo = Math.min(root.from, root.to), hi = Math.max(root.from, root.to)
            var v = Math.max(lo, Math.min(hi, root.shown + (w.angleDelta.y > 0 ? st : -st)))
            root._pend = v; root._hasPend = true
            root._emit(); wheelDone.restart(); settle.restart()
        }
    }
}
