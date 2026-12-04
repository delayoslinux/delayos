import QtQuick
import org.kde.plasma.workspace.dbus as DBus
import DelayUI

// Keeps Theme.perfMode of plasmashell in step with delay-perfmode: the script sends
// `delay-shell query perfmode <mode>` (signal org.delayos.Shell.Query on /org/delayos/Shell) when the mode
// changes from outside the shell (설정, a terminal). The Control Center chip sets it directly.
DBus.SignalWatcher {
    enabled: true
    busType: DBus.BusType.Session
    service: "org.delayos.Shell"
    path: "/org/delayos/Shell"
    iface: "org.delayos.Shell"
    function dbusQuery(target, text) {
        const m = String(text)
        if (String(target) === "perfmode" && /^(performance|balanced|saver|normal|gaming|minimal)$/.test(m) && Theme.perfMode !== m)
            Theme.perfMode = m
    }
    // the same signal carries every "delay-shell toggle|show|hide": without handlers each one logged
    // "No signal handler for dbusToggle" in the journal
    function dbusToggle(target) {}
    function dbusShow(target) {}
    function dbusHide(target) {}
}
