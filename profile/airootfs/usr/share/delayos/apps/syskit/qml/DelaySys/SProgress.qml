// 하는 일: 진행 막대예요. 얼마나 됐는지 모를 때는 띠가 좌우로 움직여요.
// 부르는 곳: android, delaystrap, drivers, macapps, settings, store, winengine의 QML.
import QtQuick
import DelayUI

// Thin accent progress line; indeterminate = a sliding 40% segment (Delay Engine dialog).
Item {
    id: root
    property real value: 0          // 0..1
    property bool indeterminate: false
    property int thickness: 3
    property color trackColor: Theme.dark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.08)
    implicitWidth: 285
    implicitHeight: thickness
    clip: true
    Rectangle { anchors.fill: parent; radius: height / 2; color: root.trackColor }
    // 주의(성능): 이걸 바꾸면 느려져요 — 채움 막대는 너비를 바꾸지 않고 옆으로 밀어요. 너비를 바꾸면 프레임마다 도형을 다시 만들어요.
    // the fill is full width and slides in from the left (translation; root clips): a growing width
    // re-tessellated the rectangle every frame of the animation
    Rectangle {
        visible: !root.indeterminate
        height: parent.height; radius: height / 2
        width: parent.width
        x: -width * (1 - Math.max(0, Math.min(1, root.value)))
        color: Theme.accent
        Behavior on x { NumberAnimation { duration: Theme.ms(200); easing.type: Easing.OutCubic } }
    }
    Rectangle {
        id: seg
        visible: root.indeterminate
        height: parent.height; radius: height / 2
        width: parent.width * 0.4
        color: Theme.accent
        NumberAnimation on x {
            running: root.indeterminate && root.visible
            loops: Animation.Infinite
            from: -seg.width; to: root.width
            duration: 1300
            easing.type: Easing.InOutQuad
        }
    }
}
