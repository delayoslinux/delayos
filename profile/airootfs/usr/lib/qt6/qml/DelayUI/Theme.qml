// 하는 일: 색, 모서리 둥글기, 글꼴, 움직임 시간 같은 디자인 값을 모아 둔 곳이에요. 저사양(lite)·전원 모드 판단도 여기 있어요.
// 부르는 곳: 싱글턴(DelayUI/qmldir). 셸(플라스모이드, DelayShell)과 모든 DelayOS 앱이 Theme.xxx 로 읽어요.
pragma Singleton
import QtQuick
import QtCore

// DelayOS design tokens (round 17: own neutral palette, Windows-like; DelayOS blue accent). Shared by the shell plasmoids and all DelayOS apps.
// Sizes are logical px at the 1920x1080 reference; Qt scales them on HiDPI.
QtObject {
    id: t
    // dark is the default; apps/plasmoids may bind this to the Plasma colour scheme
    property bool dark: true
    // true when the CPU draws the desktop (no usable GPU: llvmpipe in a VM without 3D, an old card, a broken
    // driver). Decided at boot by /usr/lib/delayos/delay-render-detect, which leaves this file in /run only
    // then. Components use it for the cheap look: opaque surfaces instead of glass, no layers or shaders.
    // Motion stays (opacity, a small scale or shift): it is cheap for the CPU scene graph.
    readonly property bool softwareRender: Qt.createComponent("file:///run/delay/SoftwareRender.qml").status === Component.Ready
    // hardware tier (docs/ko/hw-tier.md): potato | low | mid | high, from /run/delay/HwTier.qml (written at boot by
    // delay-hwtier.service; missing = high). Motion follows it through KDE's animation speed (the tier's
    // config layer: low 40 % shorter, potato instant); `lite` gives the cheap look of software rendering
    // (opaque surfaces, no blur behind them) on potato too.
    readonly property string tier: {
        const c = Qt.createComponent("file:///run/delay/HwTier.qml")
        if (c.status !== Component.Ready) return "high"
        const o = c.createObject(t)
        const v = o && o.tier ? String(o.tier) : "high"
        if (o) o.destroy()
        return v
    }
    // performance mode (delay-perfmode; Control Center chip, 설정 › 시스템 › 전원): performance | balanced | saver
    // (older names normal, gaming, minimal may still be stored: lite below checks minimal too, PerfModes.canon maps them).
    // Read once from ~/.config/delayos/PerfMode.qml (written by delay-perfmode); a switch reaches a running
    // plasmashell through DelayShell.PerfModeSync and the apps through delayapp.py (kdeglobals [DelayOS] PerfMode).
    property string perfMode: {
        const c = Qt.createComponent(StandardPaths.writableLocation(StandardPaths.ConfigLocation) + "/delayos/PerfMode.qml")
        if (c.status !== Component.Ready) return "balanced"
        const o = c.createObject(t)
        const v = o && o.mode ? String(o.mode) : "balanced"
        if (o) o.destroy()
        return v
    }
    // the cheap look: opaque surfaces instead of glass. Software rendering, the potato tier, and 절전 (older: 최소)
    // modes (KWin's blur is off there, so a see-through tint would show the wallpaper sharp behind the text)
    readonly property bool lite: softwareRender || tier === "potato" || perfMode === "minimal" || perfMode === "saver"
    property color accent: "#4D6BFE"
    readonly property color accentSoft: Qt.rgba(accent.r, accent.g, accent.b, 0.22)
    // accent used as text/glyph colour on dark surfaces (lightened so the blue stays readable)
    readonly property color accentText: dark ? Qt.tint(accent, Qt.rgba(1, 1, 1, 0.32)) : accent
    readonly property color accentBorder: Qt.rgba(accent.r, accent.g, accent.b, 0.60)
    readonly property color brandCrimson: accent      // older name: the brand colour is the DelayOS blue

    readonly property color windowBg: dark ? "#1C1C1F" : "#F3F3F5"
    readonly property color sidebar: dark ? "#1A1A1D" : "#EEEEF1"
    readonly property color card: dark ? "#2A2A2E" : "#FFFFFF"
    readonly property color cardHover: dark ? "#323236" : "#F5F5F7"
    readonly property color card2: dark ? "#37373C" : "#E9E9EC"
    readonly property color field: dark ? "#2D2D31" : "#FFFFFF"
    readonly property color fieldBorder: dark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.12)
    readonly property color text1: dark ? "#F7F7F8" : "#1B1B1F"
    readonly property color text2: dark ? "#C2C2C8" : "#5E5E66"
    readonly property color text3: dark ? "#8E8E95" : "#85858C"
    readonly property color toggleOffTrack: dark ? "#3A3A3F" : "#D6D6DB"
    readonly property color toggleOffKnob: "#A0A0A7"
    readonly property color sliderTrack: dark ? "#5A5A60" : "#C2C2C8"
    readonly property color success: "#3FB27F"
    readonly property color danger: "#D93F3F"

    // Shell surfaces (top bar, dock, popups, menus, banners): solid, never see-through. DelayOS has no glass;
    // its own look is Delay Light (DelayUI/SLight.qml): an accent light edge along a surface's top and a soft
    // accent glow around what is lit. Nothing blurs behind a surface (KWin's blur is off), so text always
    // reads and no frame pays for a blur pass. (The names stay: the shell and apps use them.)
    readonly property color glassDark: dark ? "#202024" : "#F3F3F5"
    readonly property color glassBar: dark ? "#1C1C1F" : "#EEEEF1"
    // tiles on those surfaces (Control Center): a light veil over the solid surface below
    readonly property color glassTile: dark ? Qt.rgba(1,1,1,0.06) : Qt.rgba(1,1,1,0.70)
    readonly property color glassTileHover: dark ? Qt.rgba(1,1,1,0.09) : Qt.rgba(1,1,1,0.85)
    readonly property color rim: dark ? Qt.rgba(1,1,1,0.05) : Qt.rgba(0,0,0,0.06)

    // in-window surfaces used by the DelayUI controls (apps-core)
    // Text on accent fills: white or near-black, whichever has the higher WCAG contrast with the accent.
    // (Before, white was used up to a perceived brightness of 0.72: white on 7 of the 11 accents of
    // 설정 › 색 was under 3:1, e.g. 2.1:1 on 틸 and 2.8:1 on 바이올렛. Now the worst case of any accent is
    // 4.2:1; the default blue #4D6BFE gets white at 4.3:1, 코럴 near-black at 6.5:1.)
    readonly property real accentLuma: 0.299 * accent.r + 0.587 * accent.g + 0.114 * accent.b
    function _lin(c) { return c <= 0.04045 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4) }
    // WCAG relative luminance; white wins below 0.198: (1.05 / (L + 0.05)) > ((L + 0.05) / 0.0585)
    readonly property real accentRelLuma: 0.2126 * _lin(accent.r) + 0.7152 * _lin(accent.g) + 0.0722 * _lin(accent.b)
    readonly property color textOnAccent: accentRelLuma > 0.198 ? "#14161C" : "#FFFFFF"       // accent buttons, chips, glyphs on an accent circle
    readonly property color textOnAccentDark: textOnAccent                                      // text selection, checked tiles (older name)
    readonly property color titleBar: dark ? "#1C1C1F" : "#F3F3F5"
    readonly property color popupBg: dark ? "#2B2B2F" : "#FAFAFB"      // menus, dropdown lists, find card (glass-dark look inside a window)
    readonly property color popupRim: dark ? Qt.rgba(1,1,1,0.09) : Qt.rgba(0,0,0,0.10)
    readonly property color hover: dark ? Qt.rgba(1,1,1,0.05) : Qt.rgba(0,0,0,0.045)
    readonly property color hoverStrong: dark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.07)
    readonly property color pressed: dark ? Qt.rgba(1,1,1,0.11) : Qt.rgba(0,0,0,0.10)
    readonly property color divider: dark ? Qt.rgba(1,1,1,0.06) : Qt.rgba(0,0,0,0.08)
    readonly property color buttonBg: dark ? Qt.rgba(1,1,1,0.08) : Qt.rgba(0,0,0,0.06)
    readonly property color iconTile: dark ? "#303034" : "#EAEAED"
    readonly property color pill: dark ? "#303034" : "#E9E9EC"
    readonly property color key: dark ? "#2D2D31" : "#FFFFFF"          // Calculator keys
    readonly property color keyHover: dark ? "#353539" : "#F5F5F7"
    readonly property color dangerText: "#F7706B"
    readonly property color scrim: Qt.rgba(0, 0, 0, 0.45)
    readonly property color folderPink: "#E8B23A"          // Files folder icon base (theme stream owns the real icons)
    readonly property color shadow: Qt.rgba(0, 0, 0, 0.45)

    // accent palette (Settings > Colours)
    readonly property var accents: [
        { name: "블루", color: "#4D6BFE" }, { name: "스카이", color: "#2D8CD8" }, { name: "틸", color: "#1E9E9A" },
        { name: "그린", color: "#2FA66A" }, { name: "앰버", color: "#E6A817" }, { name: "오렌지", color: "#F07A2E" },
        { name: "레드", color: "#E0464E" }, { name: "핑크", color: "#D9488B" }, { name: "바이올렛", color: "#9A5CD0" },
        { name: "인디고", color: "#6B5BD6" }, { name: "그레이", color: "#7A7F8A" } ]

    // radius scale: the one set of corners for the whole system (shell, apps, KWin window corners
    // [Round-Corners] Size, the Aurorae frame and the desktop-theme SVGs use the same numbers).
    // Everything rounds to one of these five steps or is a pill (radius = height / 2).
    readonly property int rXs: 8      // check boxes, badges, tooltips, small chips inside a control
    readonly property int rSm: 12     // list rows, menu items, hover highlights, small tiles and icon buttons
    readonly property int rMd: 16     // cards, menus, dropdown lists, multi-line inputs, notification rows
    readonly property int rLg: 22     // window corners, dock, Control Center tiles, big cards
    readonly property int rXl: 28     // popups (Start, Control Center, calendar, command bar), dialogs, banners
    // pills (buttons, toggles, single-line fields, chips, sliders) use radius = height / 2 directly.
    // (A `pill(h)` function used to sit here next to the colour property `pill` below; nothing called it, and
    // two members with one name made `Theme.pill` ambiguous: qmllint "duplicate member". The colour stays.)
    // role names (older code reads these; they are steps of the scale above)
    readonly property int rWindow: rLg
    readonly property int rPopup: rXl
    readonly property int rIsland: rXl
    readonly property int rDialog: rXl
    readonly property int rCard: rMd
    readonly property int rMenu: rMd
    readonly property int rRow: rSm
    readonly property int rButton: rSm
    readonly property int rTile: rLg
    readonly property int rDock: rLg

    // type (Inter + Noto Sans CJK KR fallback via fontconfig)
    readonly property string font: "Inter"
    readonly property string mono: "JetBrains Mono"
    readonly property int fsTiny: 11
    readonly property int fsSmall: 12
    readonly property int fsBody: 13
    readonly property int fsRow: 14
    readonly property int fsHeader: 14
    readonly property int fsTitle: 28
    readonly property int fsGreeting: 30

    // motion
    // `motion` scales every duration below: KDE's animation speed (kdeglobals [KDE] AnimationDurationFactor)
    // relative to the DelayOS default of 0.25, so 1 = the durations of the spec, 0 = no animation at all
    // (게임 모드 sets the factor to 0; so does "즉시" in the KDE speed setting). Apps get it from
    // delayapp.py (_ThemeSync, live), the shell from Kirigami.Units (DelayShell PopupWindow, dock, top bar).
    // Animations only ever move opacity, scale and translation, so they never relayout and never delay the
    // first frame of an answer: the frame after an input is drawn at once and the motion runs from there.
    property real motion: 1.0
    function ms(d) { return Math.round(d * motion) }
    readonly property int popMs: ms(120)
    readonly property int closeMs: ms(90)
    readonly property int islandMs: ms(280)
    readonly property int toastMs: ms(130)
    readonly property int fastMs: ms(140)      // hover / press feedback, small state changes
    readonly property int pageMs: ms(180)      // page and tab changes inside a window
    readonly property int listMs: ms(160)      // list rows coming and going
    readonly property int toggleMs: ms(160)    // switch thumb slide + fill cross-fade, mode chip slide
    readonly property int pressMs: ms(120)     // tile / button dip on press, back on release
    readonly property int swapMs: ms(150)      // content replaced in place (search rows, calendar month, folder, pane)
    readonly property int slideMs: ms(140)     // a selection / keyboard highlight sliding to the next row
    readonly property int staggerMs: ms(18)    // delay between rows of a cascade (results rising, list cleared)
    readonly property var easeOut: [0.2, 0.8, 0.2, 1, 1, 1]
    // Start a motion without holding up the frame that shows the change. Measured (notification banner,
    // busy stack, CPU scene graph): an animation started in the same event as the change made that first
    // frame wait for the animation timer's next tick: +4 ms input → frame. The caller puts the target in
    // its start state (new content at ≥ 35-45 % opacity, shifted); `anim` (no `from` values, or `from`
    // equal to that state) is started once that first frame has been swapped, and moves from the next
    // frame on. (Started from afterAnimating, i.e. while the first frame was being made, it still cost the
    // +4 ms.) `win`: a window, or an item in it.
    // No window (not shown yet): started at once, as before.
    property Item _winProbe: null
    function windowOf(item) {
        if (!item || item.afterAnimating) return item || null
        if (!_winProbe)
            _winProbe = Qt.createQmlObject('import QtQuick\nItem { visible: false; readonly property var win: Window.window }', t, "DelayWindowProbe")
        // (put in the window's root item: a probe in `item` itself would relayout a Layout)
        let r = item
        while (r.parent) r = r.parent
        _winProbe.parent = r
        const w = _winProbe.win
        _winProbe.parent = null
        return w
    }
    // 주의(성능): 이걸 바꾸면 느려져요 — 변화와 같은 이벤트에서 애니메이션을 시작하면 첫 프레임이 +4 ms 늦어요 (측정). 그래서 프레임이 나간 뒤 시작해요
    function startAfterFrame(win, anim) {
        if (!anim) return
        win = windowOf(win)
        if (!win || !win.frameSwapped) { anim.restart(); return }
        anim.stop()
        // one pending start per animation: a window that swaps no frame between two calls (minimised,
        // hidden right after) used to collect one connection per call, all fired at its next frame
        const old = _afterFrame.get(anim)
        if (old) {
            try { old.w.frameSwapped.disconnect(t, old.f) } catch (e) {}
        }
        // `t` as the receiver: the connection's context lives in the GUI thread, so with the threaded render
        // loop (frameSwapped comes from the render thread) the start is queued to the GUI thread
        const f = function() { win.frameSwapped.disconnect(t, f); t._afterFrame.delete(anim); anim.start() }
        _afterFrame.set(anim, { w: win, f: f })
        win.frameSwapped.connect(t, f)
    }
    property var _afterFrame: new Map()     // animation -> { w: window, f: its pending frameSwapped handler }

    // ---- keyboard focus (DelaySys / 설정 controls, Store, 작업 관리자) ----
    // One accent ring per program, moved into whichever control has the key focus, so a control costs no
    // extra item for it (a settings page has dozens). Controls take the focus from the keyboard only
    // (activeFocusOnTab; their MouseAreas do not focus), so the ring shows for keyboard use only.
    //   onActiveFocusChanged: Theme.focusRing(this, activeFocus)
    //   Keys.onUpPressed: Theme.focusStep(this, false)   (↑/↓ go through the controls like Shift+Tab / Tab)
    // The ring's owner is this singleton (it outlives every page); its visual parent is the control.
    // 주의(성능): 이걸 바꾸면 느려져요 — 포커스 테두리는 프로그램에 하나만 만들어 옮겨 써요. 컨트롤마다 두면 항목이 수십 개 늘어요
    property Item _ring: null
    function focusRing(item, on) {
        if (!item) return
        if (!on) { if (_ring && _ring.parent === item) { _ring.visible = false; _ring.parent = null } return }
        if (!_ring)
            _ring = Qt.createQmlObject('import QtQuick\nRectangle { z: 1000; anchors.fill: parent; anchors.margins: -3; '
                + 'color: "transparent"; border.width: 2; antialiasing: true; '
                + 'NumberAnimation on scale { id: a; running: false; to: 1; easing.type: Easing.OutCubic } property var anim: a; '
                + 'function settle(d) { a.stop(); if (d > 0) { scale = 1.05; a.duration = d; return true } scale = 1; return false } }', t, "DelayFocusRing")
        else if (_ring.parent === item && _ring.visible) return      // already there (a key on the same control)
        _ring.parent = item
        _ring.border.color = accent
        _ring.radius = (item.focusRadius !== undefined ? item.focusRadius : item.radius !== undefined ? item.radius : 6) + 3
        _ring.visible = true
        if (_ring.settle(ms(140)))     // shown in the first frame, settles from 5 % larger (scale only), from the next frame
            startAfterFrame(item, _ring.anim)
        ensureVisible(item)
    }
    function focusStep(item, forward) {
        const n = item.nextItemInFocusChain(forward)
        if (n && n !== item) n.forceActiveFocus(forward ? Qt.TabFocusReason : Qt.BacktabFocusReason)
    }
    // a clickable card / chip / row made of a MouseArea: the MouseArea is the Tab stop (ring on its parent);
    // Space / Enter click it, the arrows go to the previous / next stop
    //   MouseArea { id: m; activeFocusOnTab: true; onActiveFocusChanged: Theme.focusRing(parent, activeFocus)
    //               Keys.onPressed: (e) => Theme.keyClick(e, m); onClicked: ... }
    function keyClick(e, ma) {
        if (isActivate(e)) ma.clicked(null)
        else if (e.key === Qt.Key_Down || e.key === Qt.Key_Right) focusStep(ma, true)
        else if (e.key === Qt.Key_Up || e.key === Qt.Key_Left) focusStep(ma, false)
        else return
        e.accepted = true
    }
    function isActivate(e) { return e.key === Qt.Key_Space || e.key === Qt.Key_Return || e.key === Qt.Key_Enter }
    // scroll the nearest Flickable / ListView so that the item is inside it
    function ensureVisible(item) {
        let f = item.parent
        while (f && !(f.contentY !== undefined && f.contentItem !== undefined && f.flickableDirection !== undefined))
            f = f.parent
        if (!f || f.contentHeight <= f.height) return
        const p = item.mapToItem(f.contentItem, 0, 0)
        const top = p.y - 16, bottom = p.y + item.height + 16
        if (top < f.contentY) f.contentY = Math.max(f.originY, top)
        else if (bottom > f.contentY + f.height) f.contentY = Math.min(f.originY + f.contentHeight - f.height, bottom - f.height)
    }
    // spring-like ease-out: about 3 % past the target, then settles (thumbs, chips, the mode selection)
    readonly property var easeSpring: [0.3, 1.3, 0.55, 1, 1, 1]
}