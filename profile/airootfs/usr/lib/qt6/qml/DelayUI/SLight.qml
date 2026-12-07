// 하는 일: "딜레이 라이트" 효과예요. 표면 위쪽 가장자리에 강조색 빛을 그리고, lit 이면 둘레에 은은한 빛을 더해요.
// 부르는 곳: DelayShell/PopupWindow.qml, Osd.qml, 독과 상단 바(dock/main.qml, topbar/main.qml), TCard/TDialog/TMenu, 스토어 앱 등.
import QtQuick
import DelayUI

// 딜레이 라이트 (Delay Light): DelayOS's own surface effect, in place of the frosted glass other systems use.
// Surfaces stay solid (nothing behind them is blurred or shows through: no blur cost, text always reads);
// the light is on their edge instead:
//  - a thin line of the accent along the top edge, brightest in its middle (the "light edge"), always there;
//  - when `lit` (pointed at, chosen, working), a soft glow of the accent around the surface, fading in.
// Put it as the first child of a Rectangle: `SLight { radius: parent.radius; lit: ma.containsMouse }`.
// Cost: five rectangles, no shaders, no layers; the glow is not drawn while it is out.
Item {
    id: sl
    property real radius: Theme.rMd
    property bool lit: false
    property color tone: Theme.accent
    property real strength: 1.0                 // 0..1: the glow's strength
    property bool edge: true                    // the light edge
    property bool atBottom: false                 // the edge along the bottom instead (a bar at the top of the screen)
    anchors.fill: parent
    z: -1

    // the glow: three rounded rings outside the surface, each fainter (a blur without a blur)
    // 주의(성능): 이걸 바꾸면 느려져요 — 빛은 테두리 사각형 3개로 흉내 내요. 진짜 블러나 셰이더, 레이어를 쓰면 프레임마다 비용이 들어요
    Item {
        anchors.fill: parent
        opacity: sl.lit ? sl.strength : 0
        visible: opacity > 0
        Behavior on opacity { NumberAnimation { duration: Theme.ms(160); easing.type: Easing.OutCubic } }
        Repeater {
            model: [[3, 0.30], [7, 0.15], [12, 0.07]]
            Rectangle {
                anchors.fill: parent; anchors.margins: -modelData[0]
                radius: sl.radius + modelData[0]
                color: "transparent"
                border.width: modelData[0] === 3 ? 3 : 4
                border.color: Qt.rgba(sl.tone.r, sl.tone.g, sl.tone.b, modelData[1])
            }
        }
    }
    // the light edge
    Rectangle {
        visible: sl.edge
        z: 2
        x: sl.radius * 0.8; y: sl.atBottom ? parent.height - 1.5 : 0.5
        width: parent.width - 2 * x; height: 1
        gradient: Gradient { orientation: Gradient.Horizontal
            GradientStop { position: 0.0; color: Qt.rgba(sl.tone.r, sl.tone.g, sl.tone.b, 0) }
            GradientStop { position: 0.5; color: Qt.rgba(sl.tone.r, sl.tone.g, sl.tone.b, sl.lit ? 0.95 : (Theme.dark ? 0.45 : 0.35)) }
            GradientStop { position: 1.0; color: Qt.rgba(sl.tone.r, sl.tone.g, sl.tone.b, 0) } }
    }
}
