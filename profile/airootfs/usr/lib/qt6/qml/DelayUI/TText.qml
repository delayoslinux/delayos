// 하는 일: DelayOS 기본 글꼴과 색이 적용된 Text 예요.
// 부르는 곳: 부르는 곳을 찾지 못함 (DelayUI/qmldir 에 등록만 되어 있어요).
import QtQuick
import DelayUI

// Text with the DelayOS defaults (Inter 13 px, text-1). Set `secondary`/`muted` for text-2/text-3.
Text {
    property bool secondary: false
    property bool muted: false
    property bool semibold: false
    color: muted ? Theme.text3 : secondary ? Theme.text2 : Theme.text1
    font.family: Theme.font
    font.pixelSize: Theme.fsBody
    font.weight: semibold ? Font.DemiBold : Font.Normal
    verticalAlignment: Text.AlignVCenter
    elide: Text.ElideRight
}
