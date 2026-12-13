// 하는 일: 창 배경 꾸미기예요(내 그림/GIF, 포인터를 따라오는 빛, 눈 내리기). 모두 기본은 꺼져 있어요.
// 부르는 곳: main.qml 의 Loader 가 효과가 하나라도 켜졌을 때만 불러와요(외관 페이지에서 켜요).
import QtQuick
import QtQuick.Shapes
import DelayUI

// Optional window background (외관): the user's image/GIF with opacity and a dark overlay, a soft accent glow
// that follows the pointer, and slow snow. Loaded only while one of them is on. Everything is scene-graph
// work on the GPU (no Canvas, no timers in JS); the snow is 40 small rectangles with their own animations.
Item {
    id: bd
    readonly property var u: app.ui

    AnimatedImage {
        anchors.fill: parent
        visible: u.bg !== ""
        source: u.bg !== "" ? "file://" + u.bg : ""
        fillMode: Image.PreserveAspectCrop
        asynchronous: true; cache: false
        opacity: u.bgOpacity
        // 주의(성능): 이걸 바꾸면 느려져요 — 창이 앞에 있을 때만 움직여요. 뒤에 있으면 멈춰서 CPU 를 안 써요
        playing: visible && app.active
    }
    Rectangle { anchors.fill: parent; visible: u.bg !== ""; color: "black"; opacity: u.bgDim }

    // pointer glow: a radial accent falloff (Shapes, GPU) that eases after the pointer
    Shape {
        id: glow
        visible: u.glow
        width: 560; height: 560
        x: hover.point.position.x - width / 2; y: hover.point.position.y - height / 2
        opacity: Theme.dark ? 0.30 : 0.16
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: -1
            fillGradient: RadialGradient {
                centerX: 280; centerY: 280; centerRadius: 280; focalX: 280; focalY: 280
                GradientStop { position: 0.0; color: Theme.accent }
                GradientStop { position: 1.0; color: Qt.rgba(Theme.accent.r, Theme.accent.g, Theme.accent.b, 0) }
            }
            PathAngleArc { centerX: 280; centerY: 280; radiusX: 280; radiusY: 280; startAngle: 0; sweepAngle: 360 }
        }
        Behavior on x { enabled: u.glow; NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
        Behavior on y { enabled: u.glow; NumberAnimation { duration: 260; easing.type: Easing.OutCubic } }
    }
    HoverHandler { id: hover; enabled: u.glow }

    // 주의(성능): 이걸 바꾸면 느려져요 — 눈은 JS 타이머 없이 애니메이션만으로 움직여요(창이 뒤로 가면 멈춤)
    Repeater {
        model: u.snow ? 40 : 0
        Rectangle {
            readonly property real r0: Math.random()
            width: 2 + r0 * 3; height: width; radius: width / 2
            color: Theme.dark ? "white" : Theme.accent
            opacity: 0.18 + r0 * 0.3
            readonly property real x0: Math.random() * bd.width
            property real sway: 0       // NumberAnimation has no "by": the drift is its own property
            x: x0 + sway
            NumberAnimation on y { from: -10 - Math.random() * bd.height; to: bd.height + 10; duration: 9000 + r0 * 9000; loops: Animation.Infinite; running: app.active }
            SequentialAnimation on sway {
                loops: Animation.Infinite; running: app.active
                NumberAnimation { from: 0; to: 18; duration: 2600 + r0 * 1500; easing.type: Easing.InOutSine }
                NumberAnimation { from: 18; to: 0; duration: 2600 + r0 * 1500; easing.type: Easing.InOutSine }
            }
        }
    }
}
