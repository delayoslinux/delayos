// 하는 일: 설정 앱 전용 켬/끔 스위치예요. 누르면 toggled 신호를 보내요.
// 부르는 곳: 설정 페이지 Bluetooth, Display, KeyMapping, Mouse, Network, Notifications, Personalisation, Power, Sound,
//   Startup, Time, Tools, Update (qml/pages/).
import QtQuick
import DelayUI
import DelaySys
import "."

// 40x20 switch with the "켬/끔" label on its left. On: accent track, dark knob. Off: outlined track, grey knob.
// A click never writes `checked`: the switch shows the new state at once (`on`) and keeps the page's binding
// (checked: pg.st.x), so it follows the real state again as soon as the page has it. sync() drops a click
// the page refused (the switch shows `checked` again).
Item {
    id: root
    property bool checked: false
    property bool showLabel: true
    property int _pend: -1                       // -1: show `checked`; 0/1: the state clicked, until `checked` changes
    readonly property bool on: _pend < 0 ? checked : _pend === 1
    signal toggled(bool on)
    // 눌러도 checked는 직접 안 바꿔요. 눌린 모습(_pend)만 먼저 보여 주고, 진짜 값은 페이지가 바꿔요.
    function sync() { _pend = -1 }
    onCheckedChanged: _pend = -1
    implicitWidth: (showLabel ? lbl.implicitWidth + 11 : 0) + 40
    implicitHeight: 20
    opacity: enabled ? 1 : 0.45
    // keyboard: Tab / ↑ ↓ reach it, Space / Enter / ← → switch it (ring: Theme.focusRing)
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(track, activeFocus)
    function flip() { var v = !root.on; root._pend = v ? 1 : 0; root.toggled(v) }
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e) || (e.key === Qt.Key_Left && root.on) || (e.key === Qt.Key_Right && !root.on)) { root.flip(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }
    // dark knob on bright accents (as in the reference), white on deep ones
    readonly property color onKnob: Theme.accentLuma > 0.36 ? "#11131A" : "#FFFFFF"

    SText {
        id: lbl
        visible: root.showLabel
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: track.left
        anchors.rightMargin: 11
        text: root.on ? qsTr("켬") : qsTr("끔")
        font.pixelSize: 12
    }
    Rectangle {
        id: track
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 40; height: 20; radius: 10
        color: ma.containsMouse ? Theme.hover : "transparent"
        border.width: 1
        border.color: Theme.dark ? "#8A8E98" : "#7A7F8A"
        // the accent fill fades in over the outlined track (opacity only); the thumb slides with a light spring
        Rectangle {
            anchors.fill: parent; radius: height / 2
            color: ma.containsMouse ? Qt.lighter(Theme.accent, 1.08) : Theme.accent
            opacity: root.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            readonly property real d: ma.pressed ? 14 : ma.containsMouse ? 13 : 12
            width: ma.pressed ? d + 3 : d; height: d; radius: d / 2
            anchors.verticalCenter: parent.verticalCenter
            x: root.on ? parent.width - width - 4 + (12 - d) / 2 : 4 - (d - 12) / 2
            color: root.on ? root.onKnob : (Theme.dark ? "#B4B8C0" : "#5E5E66")
            Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
            Behavior on width { NumberAnimation { duration: (Theme.ms ? Theme.ms(90) : 90) } }
            Behavior on height { NumberAnimation { duration: (Theme.ms ? Theme.ms(90) : 90) } }
        }
    }
    MouseArea {
        id: ma
        anchors.fill: track
        anchors.margins: -4
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: root.flip()
    }
}
