// 하는 일: 셸 플라스모이드끼리 신호(toggle/show/hide/query)를 주고받는 통로예요. 로그인 뒤 팝업을 미리 만들지도 여기서 정해요.
// 부르는 곳: 싱글턴(DelayShell/qmldir). ShellListener.qml, LazyPopup.qml, PopupWindow.qml, org/delayos/shell/Activator.qml,
//           StartPanel.qml, winx/main.qml.
pragma Singleton
import QtQuick
import org.kde.plasma.plasma5support as P5Support
import DelayUI

// In-process bus between the DelayOS shell plasmoids (they share plasmashell's QML engine).
// The dock / top bar open a popup with ShellBus.toggle("start") instead of starting a helper
// process that sends a D-Bus signal: no fork, no Python start-up, the popup reacts in the same
// frame. `delay-shell toggle <popup>` (D-Bus, see ShellListener) still works for scripts and
// global shortcuts.
QtObject {
    id: bus

    signal toggle(string name)
    signal show(string name)
    signal hide(string name)
    signal query(string name, string text)
    // sent once, a few seconds after the shell started, when the PC has enough RAM to keep
    // the most used popups (LazyPopup { warm: true }) built ahead of their first use
    signal prewarm()
    // where the last bar click that opens a popup was (screen px) and when: the popup grows out of that point
    property point origin: Qt.point(0, 0)
    property double originAt: 0
    // the screen of the bar / dock that asked for a popup (Activator.toggle): the popup opens on that screen, not
    // on the primary one where the popup applets live (12-12: a dock / pill on every screen). Shortcuts (no click)
    // fall back to the popup's own screen.
    property rect clickScreen: Qt.rect(0, 0, 0, 0)
    property double clickScreenAt: 0
    // how far the top of the bottom bar / system pill is from the screen bottom (logical px), measured by the status
    // applet: the bottom-anchored popups (CC, calendar, clipboard) end 10 px above it. 0 = not known yet.
    property int barTop: 0
    function screenRect(fallback) {
        return clickScreenAt > 0 && Date.now() - clickScreenAt < 1500 && clickScreen.width > 0 ? clickScreen : fallback
    }

    // names with a live ShellListener in this plasmashell
    property var _names: ({})
    function register(name) { _names[name] = (_names[name] || 0) + 1 }
    function unregister(name) { if (_names[name]) _names[name]-- }
    function has(name) { return (_names[name] || 0) > 0 }

    // RAM below ~3 GB: nothing is pre-built, every popup is only built when first opened.
    // (Popups that are not kept warm are unloaded after they close, and the freed heap is handed back with
    // trimSoon(): see LazyPopup.qml.)
    property int memoryKb: 0
    property bool lowMemory: false
    readonly property string _probeCmd: "awk '/^MemTotal:/{print $2; exit}' /proc/meminfo"
    property P5Support.DataSource _probe: P5Support.DataSource {
        engine: "executable"
        connectedSources: []
        onNewData: (source, data) => {
            disconnectSource(source)
            const kb = parseInt(String(data["stdout"] || "").trim())
            if (isNaN(kb) || kb <= 0)
                return
            bus.memoryKb = kb
            // potato tier (docs/ko/hw-tier.md): nothing pre-built either, whatever the RAM (2 cores or no GPU: the
            // pre-shows would compete with the session start for the CPU)
            bus.lowMemory = kb < 3100000 || Theme.tier === "potato" || Theme.perfMode === "minimal" || Theme.perfMode === "saver"
            if (!bus.lowMemory)
                bus.prewarm()
        }
    }
    // Hand the heap that closed or unloaded popups freed back to the OS, a few seconds later: JS gc, then glibc
    // malloc_trim(0) through org.delayos.native (package delayos-desktopmenu; without it only the gc runs).
    // 12-12, 4 GB VM: every popup opened once left plasmashell at 278 MB PSS, with this 220 MB. A few ms each.
    function trimSoon() { _trimTimer.restart() }
    function cancelTrim() { _trimTimer.stop() }
    property Timer _trimTimer: Timer { interval: 3000; onTriggered: { gc(); bus._trimNow() } }
    property var _mem: undefined
    function _trimNow() {
        if (_mem === undefined) {
            try {
                _mem = Qt.createQmlObject("import QtQuick\nimport org.delayos.native\nQtObject { function trim() { return Mem.trim() } }", bus, "memtrim")
            } catch (e) {
                _mem = null
            }
        }
        if (_mem)
            _mem.trim()
    }

    // performance mode switches made outside the shell (delay-perfmode)
    property PerfModeSync _perfSync: PerfModeSync {}

    // one shot, well after the panels are up, so it never competes with login
    // 주의(성능): 이걸 바꾸면 느려져요 — 로그인과 겹치지 않게 4초 뒤에 딱 한 번만 돌아요. 반복 타이머로 만들지 마세요
    property Timer _warmTimer: Timer {
        interval: 4000
        running: true
        onTriggered: bus._probe.connectSource(bus._probeCmd)
    }
}