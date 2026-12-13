// 하는 일: 설정 줄 왼쪽에 있는 작은 네모 아이콘 칸이에요.
// 부르는 곳: controls/SRow.qml (설정 페이지에서 직접 쓰는 곳은 없어요).
import QtQuick
import DelayUI
import DelaySys
import "."

// Icon tile of a setting row: 30 px, radius 7, light grey glyph.
Rectangle {
    property string icon: ""
    property color glyph: Theme.dark ? "#C9CCD3" : "#4A4F59"
    property int size: 30
    property real glyphScale: 0.54
    width: size; height: size
    radius: Theme.rSm
    color: Theme.dark ? "#2B2E37" : "#EAEAED"
    border.width: Theme.dark ? 1 : 0
    border.color: Qt.rgba(1, 1, 1, 0.045)
    SIcon {
        anchors.centerIn: parent
        name: parent.icon
        size: Math.round(parent.size * parent.glyphScale)
        tint: parent.glyph
    }
}
