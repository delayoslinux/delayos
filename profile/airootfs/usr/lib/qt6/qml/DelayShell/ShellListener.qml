// 하는 일: 팝업 하나를 이름으로 열고 닫게 해 주는 수신기예요. 셸 안(ShellBus)과 밖(delay-shell 의 D-Bus 신호) 둘 다 들어요.
// 부르는 곳: 팝업 플라스모이드의 main.qml (start, commandbar, controlcenter, calendar, clipboard, winx, allapps).
import QtQuick
import org.kde.plasma.workspace.dbus as DBus

// Remote control for a DelayOS popup.
//  - from inside plasmashell (dock, top bar, other popups): ShellBus.toggle(name) etc.
//  - from outside: `delay-shell toggle|show|hide <name>` briefly owns org.delayos.Shell and emits
//      path /org/delayos/Shell, interface org.delayos.Shell, signal Toggle|Show|Hide(s name)
//    (Plasma's SignalWatcher dispatches signal "Foo" to the JS function "dbusFoo").
DBus.SignalWatcher {
    id: watcher
    property string name
    signal toggleRequested()
    signal showRequested()
    signal hideRequested()
    signal queryRequested(string text)

    enabled: true
    busType: DBus.BusType.Session
    service: "org.delayos.Shell"
    path: "/org/delayos/Shell"
    iface: "org.delayos.Shell"

    function dbusToggle(target) { if (String(target) === name) watcher.toggleRequested() }
    function dbusShow(target) { if (String(target) === name) watcher.showRequested() }
    function dbusQuery(target, text) { if (String(target) === name) watcher.queryRequested(String(text)) }
    function dbusHide(target) { if (String(target) === name || String(target) === "all") watcher.hideRequested() }

    readonly property Connections _local: Connections {
        target: ShellBus
        function onToggle(target) { if (target === watcher.name) watcher.toggleRequested() }
        function onShow(target) { if (target === watcher.name) watcher.showRequested() }
        function onQuery(target, text) { if (target === watcher.name) watcher.queryRequested(text) }
        function onHide(target) { if (target === watcher.name || target === "all") watcher.hideRequested() }
    }
    Component.onCompleted: ShellBus.register(name)
    Component.onDestruction: ShellBus.unregister(name)
}