/*
    DelayOS snap preview (KWin quick-tile / snap outline), found before /usr/share/kwin/outline/plasma/outline.qml
    because /usr/local/share comes first in XDG_DATA_DIRS. GPL-3.0-or-later.

    A rounded glass pane (radius 18 = DelayUI Theme.rLg, the window corner radius) in the accent colour,
    8 px inside the area the window will take. It pops in (opacity 0.45 -> 1, scale 0.94 -> 1, ease-out) and
    moves to a new area by sliding (translation) instead of resizing every frame. Durations follow KDE's
    animation speed: 170 ms at the DelayOS default, nothing when animations are off (potato, 게이밍, 최소).
*/
// 하는 일: 창을 화면 가장자리로 끌 때 보이는 "여기에 붙어요" 미리보기 틀이에요.
// 부르는 곳: KWin 이 불러요. /usr/local/share 가 XDG_DATA_DIRS 에서 먼저라서 KWin 기본 outline.qml 대신 이 파일을 찾아요.
import QtQuick
import QtQuick.Window as QuickWindow
import org.kde.kwin
import org.kde.kirigami as Kirigami

QuickWindow.Window {
    id: window
    // Kirigami's longDuration is 200 ms x AnimationDurationFactor; DelayOS ships 0.25 (= 50 ms = motion 1)
    readonly property real motion: Kirigami.Units.longDuration <= 1 ? 0 : Math.min(2, Kirigami.Units.longDuration / 50)
    function ms(d) { return Math.round(d * motion) }
    readonly property color accent: "#4D6BFE"

    flags: Qt.BypassWindowManagerHint | Qt.FramelessWindowHint
    color: "transparent"

    // outline is a context property
    x: outline.unifiedGeometry.x
    y: outline.unifiedGeometry.y
    width: outline.unifiedGeometry.width
    height: outline.unifiedGeometry.height
    visible: outline.active

    function place(animated) {
        const g = outline.geometry
        const nx = g.x - outline.unifiedGeometry.x, ny = g.y - outline.unifiedGeometry.y
        if (animated && pane.width > 0 && motion > 0) {
            // slide from where it was (translation), then take the new place
            slide.x = pane.x - nx
            slide.y = pane.y - ny
            slideAnim.restart()
        }
        pane.x = nx; pane.y = ny; pane.width = g.width; pane.height = g.height
    }
    onVisibleChanged: if (visible) { place(false); popIn.restart() }
    Connections {
        target: outline
        function onGeometryChanged() { if (window.visible) window.place(true) }
        function onUnifiedGeometryChanged() { if (window.visible) window.place(false) }
    }

    Item {
        id: pane
        transform: Translate { id: slide }
        Rectangle {
            id: glass
            anchors.fill: parent
            anchors.margins: 8
            radius: 18
            color: Qt.rgba(window.accent.r, window.accent.g, window.accent.b, 0.20)
            border.width: 2
            border.color: Qt.rgba(window.accent.r, window.accent.g, window.accent.b, 0.75)
            Rectangle {      // soft inner highlight
                anchors.fill: parent
                anchors.margins: 2
                radius: 16
                color: "transparent"
                border.width: 1
                border.color: Qt.rgba(1, 1, 1, 0.18)
            }
        }
    }
    ParallelAnimation {
        id: popIn
        NumberAnimation { target: glass; property: "opacity"; from: 0.45; to: 1; duration: window.ms(170); easing.type: Easing.OutCubic }
        NumberAnimation { target: glass; property: "scale"; from: 0.94; to: 1; duration: window.ms(170); easing.type: Easing.OutCubic }
    }
    ParallelAnimation {
        id: slideAnim
        NumberAnimation { target: slide; property: "x"; to: 0; duration: window.ms(150); easing.type: Easing.OutCubic }
        NumberAnimation { target: slide; property: "y"; to: 0; duration: window.ms(150); easing.type: Easing.OutCubic }
    }
}
