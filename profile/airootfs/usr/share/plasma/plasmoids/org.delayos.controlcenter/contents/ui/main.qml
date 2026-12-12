// 하는 일: 제어 센터 위젯이에요. 패널 자리 잡기, 집중 모드(방해 금지) 상태, 알림 기록 모델, 알림 배너를 맡아요.
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
//           여는 곳: Win+A(위젯 단축키), 상태 영역 단추(status/main.qml), `delay-shell toggle controlcenter`.
import QtQuick
import QtQuick.Layouts
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.kirigami as Kirigami
import org.kde.notificationmanager as NotificationManager
import DelayUI
import DelayShell

// DelayOS Control Center (docs/ko/ui-spec.md §6.1, Win+A; Win+N for the notifications) + notification banner "island" (§6.2).
// Headless applet; it is also the session's notification popup owner, so the stock
// org.kde.plasma.notifications applet must not be loaded (see the shell-popups report).
PlasmoidItem {
    id: root
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground
    preferredRepresentation: compactRepresentation
    // 1 px slot in the panel (0 makes Plasma fall back to the panel thickness, 45 px): the popup host must
    // not widen the "fit" system group of the split layout
    Layout.minimumWidth: 1; Layout.preferredWidth: 1; Layout.maximumWidth: 1
    // headless: hidden in the panel so it takes no slot or spacing (the split pill had ~41 px of empty space)
    Plasmoid.status: PlasmaCore.Types.HiddenStatus
    activationTogglesExpanded: false
    compactRepresentation: Item {
        Layout.minimumWidth: 0; Layout.preferredWidth: 0; Layout.maximumWidth: 0
        Layout.minimumHeight: 0; Layout.preferredHeight: 0
    }


    Item { id: geo; readonly property rect r: Qt.rect(Screen.virtualX, Screen.virtualY, Screen.width, Screen.height) }
    // place(true): its height changed while open: stay on the screen it opened on (a click on another screen's pill)
    property rect _openRect: Qt.rect(0, 0, 0, 0)
    function place(again) {
        const g = again && _openRect.width > 0 ? _openRect : (_openRect = ShellBus.screenRect(geo.r)), cc = lazy.get()
        // first open: the panel gets its real height only after this; place it again once that is in
        if (!again) Qt.callLater(function () { root.place(true) })
        cc.maxHeight = g.height - (bottomBar ? root.bottomGap : Metrics.popupTop) - Metrics.edgeMargin
        cc.posX = Math.round(g.x + g.width - Metrics.edgeMargin - cc.panelWidth)
        // taskbar layout (panel at the bottom): sit above the taskbar instead of under the top bar
        cc.posY = bottomBar ? Math.round(g.y + g.height - root.bottomGap - cc.panelHeight)
                            : Math.round(g.y + Metrics.popupTop)
        return cc
    }
    readonly property bool bottomBar: Plasmoid.location === PlasmaCore.Types.BottomEdge
    // 10 px above the bar the status applet measured (the floating pill stands higher than the taskbar)
    readonly property int bottomGap: ShellBus.barTop > 0 ? ShellBus.barTop + 10 : Metrics.taskbarTop
    // bottom-anchored: follow the height (notification list, sound device list ...)
    Connections {
        target: lazy.item
        enabled: root.bottomBar
        function onPanelHeightChanged() { root.place(true) }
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
    // 주의(성능): 이걸 바꾸면 느려져요 — warmBig 로 미리 만들어 두지 않으면 제어 센터 첫 열기가 61~139 ms 걸려요
    LazyPopup {
        id: lazy
        warmBig: true        // with 8 GB or more: built and shown once invisibly after login (first open 61 to 139 ms otherwise)
        sourceComponent: ControlCenter {
            history: historyModel
            dndOn: root.dndOn
            onToggleDnd: root.toggleDnd()
        }
    }
    // The Control Center's notification list (NotificationList.qml) reads this model. It lives here, from the
    // start of the shell, not in the panel: the panel is built at its first open (LazyPopup), and a grouped
    // model that is created when notifications already exist starts empty (measured: an ungrouped model made
    // at the same moment had both rows, the grouped one 0, also 800 ms later). So everything that arrived
    // before the Control Center was first opened, e.g. while the PC was left alone after login, was missing
    // from the list for good.
    // 이 모델은 꼭 셸 시작 때부터 여기 있어야 해요. 패널과 같이 늦게 만들면 그 전에 온 알림이 목록에서 영영 빠져요
    NotificationManager.Notifications {
        id: historyModel
        showExpired: true
        showDismissed: true
        showJobs: false
        showNotifications: true
        groupMode: NotificationManager.Notifications.GroupApplicationsFlat
        groupLimit: 1
        expandUnread: false
        sortMode: NotificationManager.Notifications.SortByDate
        urgencies: NotificationManager.Notifications.LowUrgency | NotificationManager.Notifications.NormalUrgency | NotificationManager.Notifications.CriticalUrgency
    }
    NotificationIsland {
        id: island
        screenRect: geo.r
        dnd: root.dndOn
        suppressed: lazy.item !== null && lazy.item.shown
    }
}
