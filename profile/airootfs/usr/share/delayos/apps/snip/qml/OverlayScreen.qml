// 하는 일: 캡처 화면 중 모니터 하나를 덮는 창이에요. 고른 영역은 모든 모니터가 함께 써요(Overlay.qml).
// 부르는 곳: snip/qml/Overlay.qml (모니터마다 하나).
import QtQuick
import QtQuick.Window
import DelayUI

// Snip overlay (§9.6) on one screen: frozen screen dimmed rgba(0,0,0,.35); toolbar 229×45 at top-centre
// (rectangle · freeform · window · fullscreen [· this screen] | ×); hint "영역을 드래그하여 캡처하세요";
// dragging: 1 px white rect (inside undimmed), accent crosshair, size label "823 × 140".
// The selection lives in desktop coordinates in the Overlay (g), so a drag can go on to the next screen:
// the pressed window keeps getting the pointer (positions past its edge) and every screen draws its part.
Window {
    id: os
    property var g                          // the Overlay: shared grab, mode and selection
    property var scr                        // the screen this window covers (a Qt.application.screens entry)
    property bool first: false              // the one that takes the keyboard
    screen: scr
    // this screen's top-left in desktop coordinates (from scr: until it is shown the window's own
    // screen can still be the first one)
    readonly property real ox: (scr ? scr.virtualX : 0) - g.desk.x
    readonly property real oy: (scr ? scr.virtualY : 0) - g.desk.y

    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint
    // 일부러 완전히 불투명하게 하지 않았어요. 불투명하면 일부 그래픽 카드에서 화면이 멈춰요.
    // not fully opaque on purpose: keeps KWin from direct-scanning-out this fullscreen surface
    // (vmwgfx and some old GPUs freeze the output when that fails)
    color: Qt.rgba(0, 0, 0, 0.99)
    title: qsTr("캡처 도구 오버레이")

    Connections {
        target: os.g
        function onShownChanged() {
            if (!os.g.shown) { os.hide(); return }
            if (os.scr) { os.x = os.scr.virtualX; os.y = os.scr.virtualY; os.width = os.scr.width; os.height = os.scr.height }
            os.showFullScreen(); os.raise()
            if (os.first) os.requestActivate()
        }
    }

    // the whole desktop's grab, moved so this screen's part is under this window
    Image {
        x: -os.ox; y: -os.oy
        width: os.g.desk.width; height: os.g.desk.height
        source: os.g.shot
        fillMode: Image.Stretch
        smooth: true
        cache: os.g.screens > 1             // one decode for all screens; a single screen keeps no copy
    }

    // dim everywhere except the selection (desktop → this window: minus ox/oy)
    Item {
        id: dim
        anchors.fill: parent
        readonly property rect hole: {
            const h = os.g.hole
            return h.width > 0 ? Qt.rect(h.x - os.ox, h.y - os.oy, h.width, h.height) : Qt.rect(0, 0, 0, 0)
        }
        readonly property color c: Qt.rgba(0, 0, 0, 0.35)
        // the hole clamped to this window, so a hole on another screen leaves this one fully dimmed
        readonly property real hx0: Math.max(0, Math.min(width, hole.x))
        readonly property real hx1: Math.max(0, Math.min(width, hole.x + hole.width))
        readonly property real hy0: Math.max(0, Math.min(height, hole.y))
        readonly property real hy1: Math.max(0, Math.min(height, hole.y + hole.height))
        Rectangle { x: 0; y: 0; width: parent.width; height: dim.hy0; color: dim.c }
        Rectangle { x: 0; y: dim.hy1; width: parent.width; height: parent.height - y; color: dim.c }
        Rectangle { x: 0; y: dim.hy0; width: dim.hx0; height: dim.hy1 - dim.hy0; color: dim.c }
        Rectangle { x: dim.hx1; y: dim.hy0; width: parent.width - x; height: dim.hy1 - dim.hy0; color: dim.c }
        Rectangle {
            visible: dim.hole.width > 0
            x: dim.hole.x - 1; y: dim.hole.y - 1; width: dim.hole.width + 2; height: dim.hole.height + 2
            color: "transparent"; border.width: 1; border.color: "white"
        }
    }

    // freeform path
    Canvas {
        id: free
        anchors.fill: parent
        visible: os.g.mode === "free"
        Connections { target: os.g; function onPointsChanged() { free.requestPaint() } }
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const pts = os.g.points
            if (pts.length < 2) return
            ctx.beginPath()
            ctx.moveTo(pts[0][0] - os.ox, pts[0][1] - os.oy)
            for (const p of pts) ctx.lineTo(p[0] - os.ox, p[1] - os.oy)
            ctx.strokeStyle = "white"
            ctx.lineWidth = 1.5
            ctx.stroke()
        }
    }

    // size label under the top-left corner (on the screen where the selection starts)
    Rectangle {
        visible: os.g.selActive && os.g.sw > 4 && dim.hole.x >= 0 && dim.hole.x < os.width && dim.hole.y >= 0 && dim.hole.y < os.height
        x: dim.hole.x + 2
        y: dim.hole.y + 4 + (os.g.sh > 40 ? 0 : os.g.sh)
        width: sizeText.implicitWidth + 12
        height: 20
        radius: Theme.rXs
        color: Qt.rgba(0.05, 0.06, 0.09, 0.85)
        Text {
            id: sizeText
            anchors.centerIn: parent
            text: Math.round(os.g.sw * os.g.rx) + " × " + Math.round(os.g.sh * os.g.ry)
            font.family: Theme.font; font.pixelSize: 11; color: "white"
        }
    }

    // accent crosshair at the pointer
    Item {
        visible: (os.g.mode === "rect" || os.g.mode === "free") && ma.containsMouse
        x: ma.mouseX - 9; y: ma.mouseY - 9
        width: 19; height: 19
        Rectangle { x: 9; width: 1.5; height: parent.height; color: Theme.accent }
        Rectangle { y: 9; height: 1.5; width: parent.width; color: Theme.accent }
    }

    MouseArea {
        id: ma
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: os.g.mode === "window" ? Qt.PointingHandCursor : Qt.BlankCursor
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onPressed: (m) => os.g.press(m.button === Qt.RightButton, m.x + os.ox, m.y + os.oy)
        onPositionChanged: (m) => os.g.move(pressed, m.x + os.ox, m.y + os.oy)
        onReleased: (m) => { if (m.button === Qt.LeftButton) os.g.release() }
    }

    // toolbar
    Rectangle {
        id: bar
        anchors.horizontalCenter: parent.horizontalCenter
        y: 44
        width: row.implicitWidth + 12
        height: 45
        radius: Theme.rMd
        color: Qt.rgba(8 / 255, 16 / 255, 26 / 255, 0.88)
        border.width: 1
        border.color: Qt.rgba(1, 1, 1, 0.10)
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 4
            Repeater {
                // 모니터가 둘 이상이면 '이 화면' 버튼이 더 생겨요. 전체 화면은 모든 모니터예요.
                model: [["rect", "rect", qsTr("사각형")], ["free", "lasso", qsTr("자유형")], ["window", "window", qsTr("창")],
                        ["full", "fullscreen", qsTr("전체 화면")]].concat(os.g.screens > 1 ? [["screen", "monitor", qsTr("이 화면")]] : [])
                delegate: Rectangle {
                    id: mb
                    required property var modelData
                    readonly property bool on: os.g.mode === modelData[0]
                    width: 36; height: 32; radius: Theme.rSm
                    color: on ? Theme.accent : bma.containsMouse ? Qt.rgba(1, 1, 1, 0.10) : "transparent"
                    TIcon { anchors.centerIn: parent; name: mb.modelData[1]; size: 16; color: mb.on ? Theme.textOnAccentDark : "white"; filled: mb.on && mb.modelData[0] === "rect" }
                    MouseArea {
                        id: bma; anchors.fill: parent; hoverEnabled: true
                        onClicked: {
                            if (mb.modelData[0] === "full") { os.g.finish(0, 0, os.g.desk.width, os.g.desk.height, null); return }
                            if (mb.modelData[0] === "screen") { os.g.finish(os.ox, os.oy, os.width, os.height, null); return }
                            os.g.setMode(mb.modelData[0])
                        }
                    }
                }
            }
            Rectangle { width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: Qt.rgba(1, 1, 1, 0.14) }
            Rectangle {
                width: 36; height: 32; radius: Theme.rSm
                color: xma.containsMouse ? Qt.rgba(1, 1, 1, 0.10) : "transparent"
                TIcon { anchors.centerIn: parent; name: "x"; size: 16; color: "white" }
                MouseArea { id: xma; anchors.fill: parent; hoverEnabled: true; onClicked: os.g.cancel() }
            }
        }
        MouseArea { anchors.fill: parent; z: -1; hoverEnabled: true }   // keep the crosshair off the toolbar
    }
    Text {
        visible: !os.g.selActive
        anchors.horizontalCenter: parent.horizontalCenter
        y: bar.y + bar.height + 8
        text: ({ rect: qsTr("영역을 드래그하여 캡처하세요"), free: qsTr("원하는 모양으로 그려서 캡처하세요"), window: qsTr("캡처할 창을 클릭하세요"), full: "" })[os.g.mode]
        font.family: Theme.font; font.pixelSize: 12
        color: "white"
        style: Text.Raised
        styleColor: Qt.rgba(0, 0, 0, 0.6)
    }

    Shortcut { sequence: "Escape"; onActivated: os.g.cancel() }
}
