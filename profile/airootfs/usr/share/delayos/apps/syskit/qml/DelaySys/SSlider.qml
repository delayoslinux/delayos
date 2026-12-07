// 하는 일: 좌우로 끌어 값을 고르는 슬라이더예요.
// 부르는 곳: delaystrap의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import DelayUI

// 150 px slider: 3 px track, accent fill, 12 px accent knob with a 2 px darker ring (§8.1).
Item {
    id: root
    property real from: 0
    property real to: 1
    property real value: 0.5
    property real stepSize: 0
    property bool live: true
    signal moved(real value)      // while dragging (if live)
    signal committed(real value)  // on release
    implicitWidth: 150
    implicitHeight: 20
    opacity: enabled ? 1 : 0.45
    // 끌어도 value에 직접 쓰지 않아요. 쓰면 페이지가 걸어 둔 바인딩이 끊겨요.
    // Moving the knob never writes `value` (that would end the page's binding to the real state): `shown`
    // is the knob's place while it is moved and until `value` follows; a value the page did not take
    // (write failed, "자동" pressed meanwhile) goes back by itself. A slider without a binding sets `value`
    // in its onMoved / onCommitted.
    property var _pend: undefined
    readonly property real shown: _pend !== undefined ? _pend : value
    function sync() { _pend = undefined }
    onValueChanged: if (!ma.pressed && _pend !== undefined) _pend = undefined     // (no write when nothing is pending: a write while `shown` reads `value` is a binding loop)
    Timer { id: pendT; interval: 2500; onTriggered: if (!ma.pressed) root._pend = undefined }
    function put(v) { root._pend = v; pendT.restart() }
    readonly property real pos: to > from ? Math.max(0, Math.min(1, (shown - from) / (to - from))) : 0
    // keyboard: Tab / ↑ ↓ reach it, ← → a step (5 % without a step size), Home / End
    activeFocusOnTab: true
    readonly property real focusRadius: 10
    onActiveFocusChanged: Theme.focusRing(root, activeFocus)
    Keys.onPressed: (e) => {
        var st = root.stepSize > 0 ? root.stepSize : (root.to - root.from) / 20, k = e.key, v = root.shown
        if (k === Qt.Key_Left || k === Qt.Key_Right) v = Math.max(root.from, Math.min(root.to, v + (k === Qt.Key_Right ? st : -st)))
        else if (k === Qt.Key_Home || k === Qt.Key_End) v = k === Qt.Key_End ? root.to : root.from
        else if (k === Qt.Key_Up || k === Qt.Key_Down) { Theme.focusStep(root, k === Qt.Key_Down); e.accepted = true; return }
        else return
        e.accepted = true
        root.put(v); root.moved(v); root.committed(v)
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: 6; width: parent.width - 12; height: 3; radius: 1.5
        color: Theme.sliderTrack
        Rectangle { width: parent.width * root.pos; height: parent.height; radius: 1.5; color: Theme.accent }
    }
    Rectangle {
        id: knob
        width: 12; height: 12; radius: 6
        anchors.verticalCenter: parent.verticalCenter
        x: root.pos * (root.width - 12)
        color: Theme.accent
        border.width: 2
        border.color: Qt.darker(Theme.accent, 1.35)
        scale: ma.pressed ? 1.15 : 1
    }
    MouseArea {
        id: ma
        anchors.fill: parent
        anchors.margins: -4
        cursorShape: Qt.PointingHandCursor
        function upd(mx) {
            var p = Math.max(0, Math.min(1, (mx - 6) / (root.width - 12)))
            var v = root.from + p * (root.to - root.from)
            if (root.stepSize > 0) v = Math.round(v / root.stepSize) * root.stepSize
            root.put(v)
            if (root.live) root.moved(v)
        }
        onPressed: (m) => upd(m.x - 4)
        onPositionChanged: (m) => { if (pressed) upd(m.x - 4) }
        onReleased: { pendT.restart(); root.committed(root.shown) }
        onWheel: (w) => {
            var st = root.stepSize > 0 ? root.stepSize : (root.to - root.from) / 20
            root.put(Math.max(root.from, Math.min(root.to, root.shown + (w.angleDelta.y > 0 ? st : -st))))
            root.moved(root.shown); root.committed(root.shown)
        }
    }
}
