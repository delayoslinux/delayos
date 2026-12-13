// 하는 일: 셸 팝업 창의 바탕이에요. 위치, 열고 닫는 움직임, 로그인 뒤 미리 한 번 그려 두기(warmUp)를 맡아요.
// 부르는 곳: StartPanel, CommandBar, ControlCenter, NotificationIsland, CalendarPopover, ClipEmojiPanel, winx/main.qml,
//           DelayShell/PowerMenu.qml, org/delayos/shell/BarMenu.qml 이 이걸 바탕으로 만들어요.
import QtQuick
import org.kde.plasma.core as PlasmaCore
import DelayUI

// A free-positioned popup living in plasmashell (Start, Command bar, CC, calendar ...).
// The window is exactly panelWidth x panelHeight logical px at screen position (posX, posY).
// The desktop-theme "dialogs/background" frame is kept underneath (themeFrame) because KWin
// takes the shadow from it (it is see-through itself); the DelayOS solid surface, rim, radius and Delay
// Light edge are drawn here on top, so the look does not depend on the frame's own colours.
PlasmaCore.Dialog {
    id: win

    property int panelWidth: 300
    property int panelHeight: 300
    property int posX: 0
    property int posY: 0
    property real radius: Theme.rPopup
    property color tint: Theme.glassDark
    property color rimColor: Theme.rim
    property bool themeFrame: true
    property bool lightEdge: true
    property bool takeFocus: true
    // pointer input without taking keyboard focus (the notification banner: hover pauses it, a click opens it)
    property bool acceptInput: takeFocus
    // "pop" (0.4 Motion), "island" (banner/OSD), "slide" (clipboard/emoji), "fade" (all apps)
    property string animation: "pop"
    property bool autoClose: takeFocus
    readonly property bool shown: visible && !_closing && !_warming
    default property alias contentData: body.data
    readonly property Item body: body

    property bool _closing: false
    // scale origin of the pop motion (popup-local px): the bar button that opened it, else the centre
    property bool _fromOrigin: false
    property real _ox: panelWidth / 2
    property real _oy: panelHeight / 2
    property double _autoHiddenAt: 0

    signal aboutToShow()
    signal closed()

    property int windowType: takeFocus ? PlasmaCore.Dialog.Normal : PlasmaCore.Dialog.Notification
    type: _warming ? PlasmaCore.Dialog.Notification : windowType
    flags: Qt.FramelessWindowHint | Qt.WindowStaysOnTopHint | ((takeFocus && !_warming) ? 0 : Qt.WindowDoesNotAcceptFocus)
    location: PlasmaCore.Types.Floating
    hideOnWindowDeactivate: autoClose && !_warming
    outputOnly: !acceptInput || _warming
    backgroundHints: (themeFrame && !_warming) ? PlasmaCore.Dialog.StandardBackground : PlasmaCore.Dialog.NoBackground
    visible: false
    x: posX
    y: posY

    // The first show of a window is the expensive one (35 to 140 ms measured: surface, scene graph, shaders,
    // glyphs; every later show takes 2 to 3 ms). warmUp() does it ahead of the first real open: the window is
    // shown once without its frame (no blur, no shadow) and with its content at 1 % opacity, which is enough
    // for everything to be rendered and too little to be seen; it takes no focus and no input and is hidden
    // again a moment later. (Moving it off the screen instead does not work: KWin keeps a strip of it on
    // screen.) LazyPopup calls it for the popups that are pre-built after login.
    property bool _warming: false
    property bool _warmed: false
    property int warmHoldMs: 150
    // 주의(성능): 이걸 바꾸면 느려져요 — 창의 첫 표시는 35~140 ms 걸려요(그 뒤는 2~3 ms). 그래서 미리 한 번 안 보이게 띄워 둬요
    function warmUp() {
        if (visible || _warming || _warmed)
            return
        _warming = true
        x = posX
        y = posY
        frame.opacity = 0.01
        visible = true
        warmDone.restart()
    }
    property Timer warmDone: Timer {
        interval: win.warmHoldMs
        onTriggered: if (win._warming) win.visible = false
    }

    function open() {
        if (_warming) {                 // asked for while warming up: end that first
            warmDone.stop()
            visible = false
        }
        if (visible && !_closing)
            return
        closeAnim.stop()
        _closing = false
        aboutToShow()
        // opened by a click on a bar button (dock Start, top-bar logo ...): grow out of that button
        const o = ShellBus.originAt > 0 && Date.now() - ShellBus.originAt < 600
        ShellBus.originAt = 0
        _fromOrigin = o && animation === "pop"
        _ox = _fromOrigin ? Math.max(0, Math.min(panelWidth, ShellBus.origin.x - posX)) : panelWidth / 2
        _oy = _fromOrigin ? Math.max(0, Math.min(panelHeight, ShellBus.origin.y - posY)) : panelHeight / 2
        // x/y 에 값을 직접 넣으면 위의 바인딩(x: posX)이 끊겨요. 그래서 아래 onPosXChanged/onPosYChanged 에서 손으로 따라가요
        x = posX
        y = posY
        _shownAt = Date.now()
        visible = true
        if (takeFocus)
            requestActivate()
        openAnim.restart()
    }

    // A resize that lands while the window is being mapped is lost on Wayland: Qt believes the
    // new size, the surface keeps the old one and the content stays cut off on every later open
    // (seen with the Control Center, whose brightness card appears right after the first show).
    // When the panel size changes shortly after opening, nudge the window by 1 px and back so the
    // real size is committed again. The glass frame is drawn at panelWidth x panelHeight, so the
    // extra pixel is never visible.
    // open() assigns x/y (which ends the bindings above): follow later position changes by hand
    onPosXChanged: if (visible && !_warming) x = posX
    onPosYChanged: if (visible && !_warming) y = posY

    property double _shownAt: 0
    property int _nudge: 0
    // Wayland 문제 피하기: 창이 뜨는 도중의 크기 변경이 사라져서, 1 px 늘렸다가 되돌려 진짜 크기를 다시 보내요
    function _resync() { if (visible && Date.now() - _shownAt < 1500) resyncTimer.restart() }
    onPanelHeightChanged: _resync()
    onPanelWidthChanged: _resync()
    property Timer resyncTimer: Timer {
        interval: 180
        onTriggered: { win._nudge = 1; resyncBack.restart() }
    }
    property Timer resyncBack: Timer {
        interval: 60
        onTriggered: win._nudge = 0
    }
    function close() {
        if (!visible || _closing)
            return
        openAnim.stop()
        _closing = true
        closeAnim.restart()
    }
    function toggle() {
        if (visible && !_closing && !_warming) {     // (warming up: not open; open() ends the warm-up)
            close()
            return
        }
        // a click on the dock/top-bar button first deactivates (and hides) us; ignore the
        // toggle that arrives right after, otherwise the popup would reopen at once
        if (Date.now() - _autoHiddenAt < 350)
            return
        open()
    }

    onVisibleChanged: {
        if (!visible && _warming) {
            _warming = false
            _warmed = true
            frame.opacity = 0
            return
        }
        if (!visible) {
            if (!_closing)
                _autoHiddenAt = Date.now()
            _closing = false
            frame.opacity = 0
            closed()
        }
    }

    mainItem: Item {
        id: holder
        width: Math.max(1, win.panelWidth - win.margins.left - win.margins.right)
        height: Math.max(1, win.panelHeight - win.margins.top - win.margins.bottom) + win._nudge

        // DelayOS tokens follow the active colour scheme (CC dark-mode tile / delay-darkmode)
        // (application palette = kdeglobals colour scheme, independent of the Plasma desktop theme)
        SystemPalette { id: appPalette }
        Binding { target: Theme; property: "dark"; value: appPalette.window.hslLightness < 0.5 }

        Item {
            id: frame
            x: -win.margins.left
            y: -win.margins.top
            width: win.panelWidth
            height: win.panelHeight
            opacity: 0
            transform: [
                Scale { id: hscale; origin.x: win._ox; origin.y: win._oy; xScale: 1; yScale: 1 },
                Translate { id: shift; y: 0 }
            ]

            Rectangle {
                id: glass
                anchors.fill: parent
                radius: win.radius
                color: win.tint
                border.width: 1
                border.color: win.rimColor
                // Delay Light: the accent light edge along the top (DelayOS's own look, in place of glass)
                SLight { radius: glass.radius; visible: win.lightEdge }
            }
            Item {
                id: body
                anchors.fill: parent
            }
        }

        ParallelAnimation {
            id: openAnim
            // pop: opacity 0->1, scale 0.96->1, translateY 8->0, 120 ms cubic-bezier(0.2,0.8,0.2,1)
            // (starting pop at 30 % opacity, so the first buffer already shows the panel, was tried: it made every popup's
            // first buffer 0.5 to 1.5 ms later, measured A/B; kept at 0 so the open latency does not regress)
            // 주의(성능): 이걸 바꾸면 느려져요 — from: 0 을 0.3 으로 올리면 모든 팝업의 첫 프레임이 0.5~1.5 ms 늦어져요 (A/B 측정)
            NumberAnimation { target: frame; property: "opacity"; from: 0; to: 1
                duration: win.animation === "island" ? Theme.ms(220) : win.animation === "slide" ? Theme.ms(180) : win.animation === "fade" ? Theme.ms(150) : Theme.popMs
                easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
            NumberAnimation { target: hscale; property: "xScale"
                from: win.animation === "pop" ? (win._fromOrigin ? 0.9 : 0.96) : win.animation === "island" ? 0.6 : 1; to: 1
                duration: win.animation === "island" ? Theme.islandMs : Theme.popMs
                easing.type: win.animation === "island" ? Easing.OutBack : Easing.BezierSpline
                easing.overshoot: 0.9      // ~4 % width overshoot
                easing.bezierCurve: Theme.easeOut }
            NumberAnimation { target: hscale; property: "yScale"
                from: win.animation === "pop" ? (win._fromOrigin ? 0.9 : 0.96) : 1; to: 1
                duration: Theme.popMs
                easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
            NumberAnimation { target: shift; property: "y"
                from: win.animation === "pop" && !win._fromOrigin ? 8 : win.animation === "slide" ? 40 : 0; to: 0
                duration: win.animation === "slide" ? Theme.ms(180) : Theme.popMs
                easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeOut }
        }
        SequentialAnimation {
            id: closeAnim
            ParallelAnimation {
                NumberAnimation { target: frame; property: "opacity"; to: 0; duration: win.animation === "island" ? Theme.ms(200) : Theme.closeMs }
                NumberAnimation { target: hscale; property: "xScale"; to: win.animation === "island" ? 0.6 : win.animation === "pop" ? 0.97 : 1; duration: win.animation === "island" ? Theme.ms(200) : Theme.closeMs }
                NumberAnimation { target: hscale; property: "yScale"; to: win.animation === "pop" ? 0.97 : 1; duration: Theme.closeMs }
            }
            ScriptAction { script: win.visible = false }
        }
    }
}
