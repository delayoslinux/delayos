// 하는 일: 팝업을 처음 열 때 만들어 주는 Loader 예요. warm/warmBig 이면 로그인 몇 초 뒤에 미리 만들어 둬요.
// 부르는 곳: 팝업 플라스모이드의 main.qml (start, commandbar, controlcenter, calendar, clipboard, winx).
import QtQuick
import DelayUI

// Builds a DelayOS popup (a PopupWindow with its models) on first use instead of at
// plasmashell start: the popups cost ~35 MB and about a third of the shell's start-up
// CPU time when they are all created at login.
//   LazyPopup { id: lazy; warm: true; sourceComponent: StartPanel {} }
//   function toggle() { const p = lazy.get(); place(p); p.toggle() }
// warm: also build it in the background a few seconds after login (not on low-memory PCs),
// so the first open is as fast as every later one.
// A popup that is not kept warm is unloaded unloadAfterMs after it closes (see below).
Loader {
    id: ld
    property bool warm: false
    // warmBig: the same, but only on PCs with 8 GB of RAM or more and a moment after the others (for popups
    // that are opened less often: each pre-shown window keeps 15 to 20 MB)
    // (not on the low and potato hardware tiers either: there they are built at their first open)
    property bool warmBig: false
    readonly property int bigMemoryKb: 7600000

    // 주의(성능): 이걸 바꾸면 느려져요 — 로그인 때 팝업을 전부 만들면 메모리 약 35 MB 와 셸 시작 CPU 의 1/3 쯤을 써요
    active: false
    asynchronous: false
    visible: false
    // pre-built popups also get their first (slow) show out of the way, invisibly: PopupWindow.warmUp()
    property bool _pre: false
    onLoaded: if (_pre && item && item.warmUp) item.warmUp()

    // the popup, created now if needed
    // 미리 만드는 중(Loading)에 열라고 하면 asynchronous 를 꺼서 지금 바로 끝내요. 그 다음에 item 을 돌려줘요
    function get() {
        if (status === Loader.Loading)
            asynchronous = false          // finish a background build at once
        if (!active)
            active = true
        return item
    }

    function _prebuild() {
        if (!ld.active) {
            ld._pre = true
            ld.asynchronous = true
            ld.active = true
        }
    }
    Timer { id: later; interval: 1500; onTriggered: ld._prebuild() }

    // Popups that are not kept warm are taken down again a while after they close (12-12: every popup
    // opened once kept ~125 MB PSS in plasmashell for the rest of the session). Kept: warm ones, and warmBig
    // ones on the PCs where they are pre-built (there the RAM was spent on purpose for a fast first open).
    // 주의: 닫힌 뒤에만 내려요. 다시 열면 처음 열 때처럼 새로 만들어요 (QML 캐시가 있어서 수십 ms).
    property int unloadAfterMs: 20000
    readonly property bool keep: warm || (warmBig && ShellBus.memoryKb >= bigMemoryKb && Theme.tier !== "low" && Theme.tier !== "potato")
    Timer {
        id: unloadTimer
        interval: ld.unloadAfterMs
        onTriggered: {
            if (ld.keep || !ld.item || ld.item.visible) return
            ld._pre = false
            ld.active = false
            ld.asynchronous = false
            ShellBus.trimSoon()
        }
    }
    // closing also frees memory (search results, the closed window's buffers): ShellBus.trimSoon() gives it back
    Connections {
        target: ld.item
        ignoreUnknownSignals: true
        function onClosed() { if (!ld.keep) unloadTimer.restart(); ShellBus.trimSoon() }
        function onAboutToShow() { unloadTimer.stop(); ShellBus.cancelTrim() }
        function onVisibleChanged() { if (ld.item && ld.item.visible) { unloadTimer.stop(); ShellBus.cancelTrim() } }
    }
}
