import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.notificationmanager as NotificationManager
import DelayUI
import DelayShell

// DelayOS Control Center (docs/ui-spec.md §6.1, Meta+A) + notification banner "island" (§6.2).
// Headless applet; it is also the session's notification popup owner, so the stock
// org.kde.plasma.notifications applet must not be loaded (see the shell-popups report).
PlasmoidItem {
    id: root
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    preferredRepresentation: compactRepresentation
    activationTogglesExpanded: false
    compactRepresentation: Item {
        Layout.minimumWidth: 0; Layout.preferredWidth: 0; Layout.maximumWidth: 0
        Layout.minimumHeight: 0; Layout.preferredHeight: 0
    }


    Item { id: geo; readonly property rect r: Qt.rect(Screen.virtualX, Screen.virtualY, Screen.width, Screen.height) }
    function place() {
        const g = geo.r, cc = lazy.get()
        cc.maxHeight = g.height - (bottomBar ? Metrics.taskbarTop : Metrics.popupTop) - Metrics.edgeMargin
        cc.posX = Math.round(g.x + g.width - Metrics.edgeMargin - cc.panelWidth)
        // taskbar layout (panel at the bottom): sit above the taskbar instead of under the top bar
        cc.posY = bottomBar ? Math.round(g.y + g.height - Metrics.taskbarTop - cc.panelHeight)
                            : Math.round(g.y + Metrics.popupTop)
        return cc
    }
    readonly property bool bottomBar: Plasmoid.location === PlasmaCore.Types.BottomEdge
    // bottom-anchored: follow the height (notification list, sound device list ...)
    Connections {
        target: lazy.item
        enabled: root.bottomBar
        function onPanelHeightChanged() { root.place() }
    }
    function toggle() { place().toggle() }

    Connections { target: Plasmoid; function onActivated() { root.toggle() } }
    ShellListener {
        name: "controlcenter"
        onToggleRequested: root.toggle()
        onShowRequested: root.place().open()
        onHideRequested: if (lazy.item) lazy.item.close()
    }

    // shared notification settings (Focus = do not disturb)
    NotificationManager.Settings { id: notifSettings; live: true }
    // live: re-read plasmanotifyrc when another program changes it with KConfig's change notice (설정 › 알림 ›
    // 방해 금지). Without it the banner kept showing until plasmashell restarted. The value must be in KConfig's
    // date format ("2100,1,1,0,0,0"); an ISO date is not read as a date (Focus stays off).
    readonly property bool dndOn: {
        root._dndTick       // new Date() alone never re-evaluates: Focus with an end time stayed on after it
        const until = notifSettings.notificationsInhibitedUntil
        return (!isNaN(until) && until > new Date()) || notifSettings.notificationsInhibitedByApplication
    }
    property int _dndTick: 0
    Timer {     // fires when Focus is due to end (in steps of at most ~24 days, the longest Timer interval)
        readonly property real left: {
            root._dndTick
            const until = notifSettings.notificationsInhibitedUntil
            return isNaN(until) ? -1 : until - Date.now()
        }
        running: left > 0
        repeat: true
        interval: Math.min(Math.max(left + 250, 250), 2000000000)
        onTriggered: root._dndTick++
    }
    function toggleDnd() {
        if (dndOn) {
            notifSettings.notificationsInhibitedUntil = undefined
            notifSettings.revokeApplicationInhibitions()
        } else {
            const d = new Date()
            d.setFullYear(d.getFullYear() + 1)
            notifSettings.notificationsInhibitedUntil = d
        }
        notifSettings.save()
    }
    Binding { target: NotificationManager.Server; property: "inhibited"; value: root.dndOn }

    // the panel (network, sound, brightness, notification list ...) is built on first use;
    // the notification banner below is always there
    LazyPopup {
        id: lazy
        warmBig: true        // with 8 GB or more: built and shown once invisibly after login (first open 61 to 139 ms otherwise)
        sourceComponent: ControlCenter {
            dndOn: root.dndOn
            onToggleDnd: root.toggleDnd()
        }
    }
    NotificationIsland {
        id: island
        screenRect: geo.r
        suppressed: root.dndOn || (lazy.item !== null && lazy.item.shown)
    }
}
