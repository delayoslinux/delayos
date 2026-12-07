// 하는 일: 켜고 끄는 스위치예요.
// 부르는 곳: android와 delaystrap의 QML. 설정 페이지는 settings/qml/controls/의 같은 이름 파일을 대신 써요.
import QtQuick
import DelayUI

// 40x20 toggle with a 14 px knob and the "켬/끔" label on its left (§8.1).
Item {
    id: root
    property bool checked: false
    property bool showLabel: true
    signal toggled(bool on)
    implicitWidth: (showLabel ? lbl.implicitWidth + 10 : 0) + 40
    implicitHeight: 20
    opacity: enabled ? 1 : 0.45
    // keyboard: Tab / ↑ ↓ reach it, Space / Enter / ← → switch it
    activeFocusOnTab: true
    onActiveFocusChanged: Theme.focusRing(track, activeFocus)
    // 눌러도 checked에 직접 쓰지 않아요. 쓰면 페이지가 걸어 둔 바인딩이 끊겨요.
    // A click never writes `checked`: the page binds it to the real state (checked: !!cfg.x), and an
    // assignment would end that binding for good (the switch then no longer followed a preset, a profile
    // import, or a write that failed). `on` shows the pick until `checked` changes; a pick the page did
    // not take (write refused, dialog cancelled) goes back by itself. A switch without a binding sets
    // `checked` in its onToggled.
    property var _pend: undefined
    readonly property bool on: _pend !== undefined ? _pend : checked
    function sync() { _pend = undefined }
    onCheckedChanged: _pend = undefined
    Timer { id: pendT; interval: 2500; onTriggered: root._pend = undefined }
    function flip() { var v = !root.on; root._pend = v; pendT.restart(); root.toggled(v) }
    Keys.onPressed: (e) => {
        if (Theme.isActivate(e) || (e.key === Qt.Key_Left && root.on) || (e.key === Qt.Key_Right && !root.on)) { root.flip(); e.accepted = true }
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) { Theme.focusStep(root, e.key === Qt.Key_Down); e.accepted = true }
    }

    SText {
        id: lbl
        visible: root.showLabel
        anchors.verticalCenter: parent.verticalCenter
        anchors.right: track.left
        anchors.rightMargin: 10
        text: root.on ? qsTr("켬") : qsTr("끔")
        font.pixelSize: 12
    }
    Rectangle {
        id: track
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        width: 40; height: 20; radius: 10
        color: Theme.dark ? "transparent" : "#FFFFFF"
        border.width: 1
        border.color: Theme.toggleOffKnob
        // the accent fill fades in over the outlined track (opacity), the thumb slides with a light spring
        Rectangle {
            anchors.fill: parent; radius: height / 2; color: Theme.accent
            opacity: root.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.OutCubic } }
        }
        Rectangle {
            width: 14; height: 14; radius: 7
            y: 3
            x: root.on ? 23 : 3
            color: root.on ? "#FFFFFF" : Theme.text2
            Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
        }
    }
    MouseArea {
        anchors.fill: parent
        cursorShape: Qt.PointingHandCursor
        onClicked: root.flip()
    }
}
