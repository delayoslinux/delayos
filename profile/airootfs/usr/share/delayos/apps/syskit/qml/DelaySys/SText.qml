// 하는 일: 시스템 앱의 기본 글자예요. 글꼴과 색을 테마에 맞춰요.
// 부르는 곳: 시스템 앱 QML 거의 전부와 DelaySys의 다른 부품들.
import QtQuick
import DelayUI

// Label with DelayOS defaults. role: "body" | "sub" | "muted" | "header" | "title"
Text {
    property string role: "body"
    color: role === "sub" ? Theme.text2 : role === "muted" ? Theme.text3 : Theme.text1
    font.family: Theme.font
    font.pixelSize: role === "sub" ? 11.5 : role === "header" ? 13 : role === "title" ? 28 : 13
    font.weight: (role === "header" || role === "title") ? Font.DemiBold : Font.Normal
    elide: Text.ElideRight
    renderType: Text.NativeRendering
}
