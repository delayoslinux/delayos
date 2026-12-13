// 하는 일: 그림이나 카드의 네 모서리를 둥글게 보이게 해요. 바깥 색으로 모서리를 덮어 칠하는 방식이에요.
// 부르는 곳: settings/qml/main.qml (프로필 사진), components/PreviewThumb.qml, 설정 페이지 Accounts, Background, Personalisation.
import QtQuick

// Rounds the corners of the item it fills by painting a ring in the surrounding colour (no FBO, works on any renderer).
Rectangle {
    property color bg: "black"
    property real r: 8
    readonly property int pad: Math.ceil(r * 0.4) + 1
    anchors.fill: parent
    // 진짜로 잘라내는 게 아니에요. 바깥쪽에 bg 색 테두리를 두껍게 둘러서 모서리를 가려요.
    anchors.margins: -pad
    radius: r + pad
    color: "transparent"
    border.width: pad
    border.color: bg
}
