// 하는 일: 화면 전체를 덮는 캡처 화면이에요. 사각형, 자유형, 창, 전체 화면(모니터가 여럿이면 이 화면도) 중에서 찍을 곳을 골라요.
// 부르는 곳: snip/qml/Main.qml.
import QtQuick
import QtQuick.Window
import QtQml

// The capture overlay over every screen: one OverlayScreen window per screen, one grab of the whole
// desktop (spectacle -f: the bounding box of all screens), one selection in desktop coordinates
// (logical px from the desktop's top-left), so a region can lie on one screen or across several.
Item {
    id: ov
    property url shot: ""
    property int pxW: 1
    property int pxH: 1
    property string mode: "rect"            // rect | free | window | full
    property var wins: []                   // desktop coordinates
    property int hoverWin: -1
    property bool shown: false
    property rect desk: Qt.rect(0, 0, 1, 1)
    readonly property int screens: Qt.application.screens.length
    // 화면 좌표에 이 배율을 곱하면 그림의 실제 픽셀 좌표예요.
    readonly property real rx: pxW / Math.max(1, desk.width)
    readonly property real ry: pxH / Math.max(1, desk.height)
    signal done(url cropped)
    signal cancelled()

    // the selection (rect mode) and the freeform path
    property bool selActive: false
    property real ax: 0
    property real ay: 0
    property real bx: 0
    property real by: 0
    readonly property real sx: Math.min(ax, bx)
    readonly property real sy: Math.min(ay, by)
    readonly property real sw: Math.abs(bx - ax)
    readonly property real sh: Math.abs(by - ay)
    property var points: []
    readonly property rect hole: selActive ? Qt.rect(sx, sy, sw, sh)
                                : (mode === "window" && hoverWin >= 0 && hoverWin < wins.length) ? Qt.rect(wins[hoverWin].x, wins[hoverWin].y, wins[hoverWin].w, wins[hoverWin].h)
                                : Qt.rect(0, 0, 0, 0)

    function start(url, w, h) {
        shot = url; pxW = w; pxH = h
        let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity
        for (const s of Qt.application.screens) {
            x0 = Math.min(x0, s.virtualX); y0 = Math.min(y0, s.virtualY)
            x1 = Math.max(x1, s.virtualX + s.width); y1 = Math.max(y1, s.virtualY + s.height)
        }
        desk = isFinite(x0) ? Qt.rect(x0, y0, x1 - x0, y1 - y0) : Qt.rect(0, 0, w, h)
        selActive = false; points = []; hoverWin = -1; wins = []
        shown = true
        // 주의(성능): 이걸 바꾸면 느려져요 — 창 목록은 "창" 모드에서만 받아요. 늘 받으면 캡처 화면이 늦게 떠요.
        // the window list (a KWin script and three D-Bus calls on this thread) only for the 창 mode
        if (mode === "window") backend.requestWindows()
    }
    function setMode(m) {
        mode = m; selActive = false; points = []
        if (mode === "window" && !wins.length) backend.requestWindows()
    }
    // x, y, w, h in desktop coordinates; poly: [[x, y], ..] in desktop coordinates (freeform) or null
    function finish(x, y, w, h, poly) {
        const out = backend.crop(shot, x * rx, y * ry, w * rx, h * ry, poly ? JSON.stringify(poly.map(p => [p[0] * rx, p[1] * ry])) : "")
        shown = false
        if (out) done(out); else cancelled()
    }
    // (dropGrab: the backend lets go of the grab it decoded ahead for crop(), see snip/main.py _decode_ahead)
    function cancel() { backend.dropGrab(); shown = false; cancelled() }

    // pointer events from the screen windows, in desktop coordinates
    function press(right, x, y) {
        if (right) { cancel(); return }
        if (mode === "rect") { ax = bx = x; ay = by = y; selActive = true }
        else if (mode === "free") points = [[x, y]]
    }
    function move(pressed, x, y) {
        if (mode === "rect" && selActive && pressed) { bx = x; by = y }
        else if (mode === "free" && pressed) { const p = points; p.push([x, y]); points = p }
        else if (mode === "window") {
            let hit = -1
            for (let i = 0; i < wins.length; ++i) {
                const w = wins[i]
                if (x >= w.x && x < w.x + w.w && y >= w.y && y < w.y + w.h) { hit = i; break }
            }
            hoverWin = hit
        }
    }
    function release() {
        if (mode === "rect" && selActive) {
            if (sw < 3 || sh < 3) { selActive = false; return }
            finish(sx, sy, sw, sh, null)
        } else if (mode === "free" && points.length > 2) {
            const xs = points.map(p => p[0]), ys = points.map(p => p[1])
            const x0 = Math.min(...xs), y0 = Math.min(...ys)
            finish(x0, y0, Math.max(...xs) - x0, Math.max(...ys) - y0, points)
        } else if (mode === "window" && hoverWin >= 0) {
            const w = wins[hoverWin]
            const x = Math.max(0, w.x), y = Math.max(0, w.y)
            finish(x, y, Math.min(desk.width, w.x + w.w) - x, Math.min(desk.height, w.y + w.h) - y, null)
        }
    }

    Connections {
        target: backend
        // KWin gives window frames in its global coordinates: moved to the desktop's top-left
        function onWindowsReady(json) {
            let l = []
            try { l = JSON.parse(json) } catch (e) { l = [] }
            ov.wins = l.map(w => ({ x: w.x - ov.desk.x, y: w.y - ov.desk.y, w: w.w, h: w.h, caption: w.caption }))
        }
    }

    Instantiator {
        model: Qt.application.screens
        delegate: OverlayScreen {
            g: ov
            scr: modelData
            first: index === 0
        }
    }
}
