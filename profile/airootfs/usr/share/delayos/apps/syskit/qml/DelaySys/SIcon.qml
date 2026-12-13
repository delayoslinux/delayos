// 하는 일: 작은 아이콘 하나를 그려요.
// 부르는 곳: 시스템 앱 QML 거의 전부와 DelaySys의 다른 부품들.
import QtQuick
import org.kde.kirigami as Kirigami
import DelayUI

// Monochrome theme icon tinted to `color` (symbolic Breeze/DelayOS icons), or a full-colour icon when color is transparent.
Kirigami.Icon {
    property string name: ""
    property int size: 16
    property color tint: Theme.text2
    // "g:<name>" = DelayOS line glyph shipped with DelaySys (glyphs/<name>.svg)
    source: name.indexOf("g:") === 0 ? Qt.resolvedUrl("glyphs/" + name.substr(2) + ".svg") : name
    implicitWidth: size
    implicitHeight: size
    width: size
    height: size
    color: tint
    isMask: tint.a > 0
    roundToIconSize: false
}
