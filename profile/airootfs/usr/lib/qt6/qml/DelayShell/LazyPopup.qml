import QtQuick
import DelayUI

// Builds a DelayOS popup (a PopupWindow with its models) on first use instead of at
// plasmashell start: the popups cost ~35 MB and about a third of the shell's start-up
// CPU time when they are all created at login.
//   LazyPopup { id: lazy; warm: true; sourceComponent: StartPanel {} }
//   function toggle() { const p = lazy.get(); place(p); p.toggle() }
// warm: also build it in the background a few seconds after login (not on low-memory PCs),
// so the first open is as fast as every later one.
// Once built a popup stays: destroying it frees almost nothing and rebuilding grows the heap.
Loader {
    id: ld
    property bool warm: false
    // warmBig: the same, but only on PCs with 8 GB of RAM or more and a moment after the others (for popups
    // that are opened less often: each pre-shown window keeps 15 to 20 MB)
    // (not on the low and potato hardware tiers either: there they are built at their first open)
    property bool warmBig: false
    readonly property int bigMemoryKb: 7600000

    active: false
    asynchronous: false
    visible: false
    // pre-built popups also get their first (slow) show out of the way, invisibly: PopupWindow.warmUp()
    property bool _pre: false
    onLoaded: if (_pre && item && item.warmUp) item.warmUp()

    // the popup, created now if needed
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
    Connections {
        target: (ld.warm || ld.warmBig) ? ShellBus : null
        function onPrewarm() {
            if (ld.warm)
                ld._prebuild()
            else if (ShellBus.memoryKb >= ld.bigMemoryKb && Theme.tier !== "low" && Theme.tier !== "potato")
                later.start()
        }
    }
}