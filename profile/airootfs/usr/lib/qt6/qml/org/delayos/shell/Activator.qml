import QtQuick
import org.kde.plasma.core as PlasmaCore
import DelayShell

// Opens/closes other DelayOS shell plasmoids (Start, Control Center, calendar, command bar).
// 1) If the applet lives in the same panel, emit its activated() signal (= its global shortcut).
// 2) Otherwise use the in-process ShellBus (DelayShell): the popup's ShellListener reacts at once,
//    without starting a helper process.
// 3) Otherwise ask /usr/local/bin/delay-shell-activate, which finds it in any panel.
Item {
    id: act
    property var containment: null
    visible: false

    Exec { id: sh }

    function find(pluginId) {
        if (!containment || !containment.applets) return null
        var list = containment.applets
        for (var i = 0; i < list.length; ++i)
            if (list[i] && list[i].pluginName === pluginId) return list[i]
        return null
    }
    function isOpen(applet) {
        return !!applet && (applet.status === PlasmaCore.Types.RequiresAttentionStatus
                            || applet.status === PlasmaCore.Types.AcceptingInputStatus)
    }
    // what = start | search | taskview | controlcenter | calendar | <plugin id>
    // src (optional): the bar button that was clicked; the popup grows out of it (DelayShell PopupWindow)
    function toggle(what, src) {
        if (src) {
            const p = src.mapToGlobal(src.width / 2, src.height / 2)
            ShellBus.origin = Qt.point(p.x, p.y)
            ShellBus.originAt = Date.now()
        }
        var ids = { "start": "org.delayos.start", "controlcenter": "org.delayos.controlcenter",
                    "calendar": "org.delayos.calendar", "search": "org.delayos.commandbar" }
        var a = find(ids[what] || what)
        if (a) { a.activated(); return }
        var popup = what === "search" ? "commandbar" : what
        if (ShellBus.has(popup)) { ShellBus.toggle(popup); return }
        sh.run("/usr/local/bin/delay-shell-activate " + what)
    }
    function run(cmd) { sh.run(cmd) }
}
