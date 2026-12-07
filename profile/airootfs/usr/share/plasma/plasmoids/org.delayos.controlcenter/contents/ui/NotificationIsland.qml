// 하는 일: 화면 위 가운데에 뜨는 알림 배너예요 (5초 뒤 사라짐, 단추가 있으면 30초).
// 부르는 곳: plasmoids/org.delayos.controlcenter/contents/ui/main.qml (셸 시작 때부터 항상 있어요).
import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.plasma.core as PlasmaCore
import org.kde.layershell as LayerShell
import org.kde.notificationmanager as NotificationManager
import DelayUI
import DelayShell

// §6.2 notification banner ("island"): 437x80, top-centre at y=6 over the top bar,
// indigo-tinted glass, radius 18; app · 지금 / summary / body; "+N" stack badge.
// Expands from 0.6 width (island motion), auto-dismisses after 5 s, hover pauses, click opens.
// A notification with actions (업데이트 / 나중에 of delay-update-notify, an app's reply buttons) shows them as
// buttons at the bottom right and stays 30 s: put away after 5 s, its sender got "expired" before anyone could
// choose (the Control Center list cannot run an action of a notification that was closed).
PopupWindow {
    id: island
    panelWidth: 437
    panelHeight: 80
    radius: Theme.rIsland
    tint: Theme.dark ? "#0E1224" : Theme.glassDark
    rimColor: Qt.rgba(1, 1, 1, Theme.dark ? 0.14 : 0.5)
    animation: "island"
    takeFocus: false
    acceptInput: true                    // hover pauses the 5 s timer, a click runs the default action
    windowType: PlasmaCore.Dialog.Notification
    // layer-shell surface: KWin would otherwise keep a notification below the top bar's strut
    LayerShell.Window.anchors: LayerShell.Window.AnchorTop
    LayerShell.Window.layer: LayerShell.Window.LayerOverlay
    LayerShell.Window.exclusionZone: -1
    LayerShell.Window.keyboardInteractivity: LayerShell.Window.KeyboardInteractivityNone
    LayerShell.Window.scope: "delayos-island"

    property rect screenRect: Qt.rect(0, 0, 1920, 1080)
    property bool suppressed: false      // Control Center open: everything goes to its list
    // Focus (집중 모드): banners are silenced, except critical ones (a battery about to run out, a disk that is
    // failing, an alarm): those still show, as with Windows' "priority only". They are rare and are sent to be seen.
    property bool dnd: false
    readonly property int timeoutMs: 5000
    readonly property int actionTimeoutMs: 30000

    posX: Math.round(screenRect.x + (screenRect.width - panelWidth) / 2)
    posY: Math.round(screenRect.y + 6)

    NotificationManager.Notifications {
        id: plain
        showExpired: false
        showDismissed: false
        showJobs: false
        showNotifications: true
        showAddedDuringInhibition: false
        groupMode: NotificationManager.Notifications.GroupDisabled
        sortMode: NotificationManager.Notifications.SortByDate
        sortOrder: Qt.DescendingOrder
        urgencies: NotificationManager.Notifications.NormalUrgency | NotificationManager.Notifications.CriticalUrgency
    }
    // (One model for both states. The model's own filters cannot do the Focus rule: measured with Plasma 6,
    // a normal notification that arrives during Focus is a row of this model, "added during inhibition" or
    // not, and of a second model limited to critical urgency as well. So the rule is applied here, in
    // _sync(): during Focus every row that is not critical is expired, i.e. moved to the list unseen.)
    readonly property var src: plain
    // Follow the rows themselves, not `count`: when a banner expires, `count` changes while the row is
    // still being taken out, and reading row 0 then gave `undefined`. The banner took that for a new
    // notification, stayed "open" with nothing in it and never opened again (every later notification
    // went unseen). rowsRemoved / rowsInserted come once the model has settled; dataChanged refreshes
    // a notification that was replaced (same id, new text).
    Connections {
        target: plain
        function onRowsInserted() { island.sync() }
        function onRowsRemoved() { island.sync() }
        function onModelReset() { island.sync() }
        function onLayoutChanged() { island.sync() }
        function onDataChanged() { island.sync() }
    }

    // the banner shows the newest pending notification; "+N" counts the others
    property int currentId: 0
    // IdRole is the first custom role (Qt::UserRole + 1) of the notification models
    readonly property int idRole: NotificationManager.Notifications.IdRole !== undefined ? NotificationManager.Notifications.IdRole : Qt.UserRole + 1
    property string appName
    property string summary
    property string bodyText
    property var iconSource: ""
    // the notification's actions besides the default one (names and their labels), at most two shown
    property var actNames: []
    property var actLabels: []
    readonly property bool hasActions: actNames.length > 0
    // set by sync() from rowCount(): a binding on the model's `count` lagged behind its rows (with two
    // notifications pending it still gave 0 and the "+1" badge never showed)
    property int extra: 0

    function rowOf(id) {
        const popups = island.src
        for (let i = 0, n = popups.rowCount(); i < n; i++)
            if (popups.data(popups.index(i, 0), idRole) === id)
                return i
        return -1
    }
    function expireAll(m, keepCritical) {
        for (let i = m.rowCount() - 1; i >= 0; i--) {
            const idx = m.index(i, 0)
            if (keepCritical && m.data(idx, NotificationManager.Notifications.UrgencyRole) === NotificationManager.Notifications.CriticalUrgency)
                continue
            m.expire(idx)
        }
    }
    // sync() is called from the model's own change signals: the work is done once the model has settled
    // (it expires rows, which must not happen inside rowsInserted)
    // 순서 중요: 모델 신호 안에서 바로 expire 하면 안 돼요. callLater 로 모델이 정리된 뒤에 한 번만 처리해요
    function sync() { Qt.callLater(_sync) }
    function _sync() {
        const popups = island.src
        if (dnd && !suppressed)
            expireAll(popups, true)
        const rows = popups.rowCount()
        extra = Math.max(0, rows - 1)
        if (rows === 0 || suppressed) {
            hideTimer.stop()
            close()
            return
        }
        const idx = popups.index(0, 0)
        const id = popups.data(idx, idRole)
        if (id === undefined || id === null) {      // a row in the middle of going away: nothing to show
            hideTimer.stop()
            close()
            return
        }
        appName = popups.data(idx, NotificationManager.Notifications.ApplicationNameRole) || Tr.t("알림")
        summary = popups.data(idx, NotificationManager.Notifications.SummaryRole) || ""
        bodyText = String(popups.data(idx, NotificationManager.Notifications.BodyRole) || "").replace(/<[^>]*>/g, "").replace(/\n/g, " ")
        iconSource = popups.data(idx, NotificationManager.Notifications.IconNameRole)
                     || popups.data(idx, NotificationManager.Notifications.ApplicationIconNameRole) || ""
        const an = popups.data(idx, NotificationManager.Notifications.ActionNamesRole) || []
        const al = popups.data(idx, NotificationManager.Notifications.ActionLabelsRole) || []
        const names = [], labels = []
        for (let i = 0; i < an.length && names.length < 2; i++) {
            if (an[i] === "default" || !al[i]) continue
            names.push(an[i]); labels.push(al[i])
        }
        actNames = names; actLabels = labels
        if (id !== currentId || !visible || _closing) {
            const swap = visible && !_closing && currentId !== 0
            const newer = id > currentId           // (notification ids only grow)
            currentId = id
            if (!visible || _closing) open()      // (also when the last banner is still fading out)
            else if (swap) swapIn(newer)
            hideTimer.restart()
        }
    }
    // A busy stack: the banner is up and another notification takes its place. The new one is drawn in that
    // same frame at 45 % and settles (swapMs): a newer one drops in from above, the next older one (the shown
    // one went away) rises from below. The "+N" badge pops when the count goes up. Opacity, translation and
    // scale only; nothing runs with motion 0 (게이밍 / 최소 / potato).
    function swapIn(fromAbove) {
        if (Theme.motion <= 0 || Theme.swapMs <= 0)
            return
        swapAnim.stop()
        swapShift.y = fromAbove ? -7 : 7
        tile.opacity = texts.opacity = 0.45
        // started while the first frame with the new content is being made (Theme.startAfterFrame): started
        // here, it made that frame wait for the next animation tick, +4 ms measured
        // 주의(성능): 이걸 바꾸면 느려져요 — 여기서 바로 swapAnim.start() 하면 새 알림이 그려지는 프레임이 +4 ms 늦어요 (측정)
        Theme.startAfterFrame(island, swapAnim)
    }
    onVisibleChanged: if (!visible) {          // hidden before the motion ran: rest state
        swapAnim.stop(); badgePop.stop()
        tile.opacity = texts.opacity = badge.scale = 1
        swapShift.y = 0
    }
    Translate { id: swapShift }
    ParallelAnimation {
        id: swapAnim
        NumberAnimation { targets: [tile, texts]; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
        NumberAnimation { target: swapShift; property: "y"; to: 0; duration: Theme.swapMs; easing.type: Easing.OutCubic }
    }
    property int _shownExtra: 0
    onExtraChanged: {
        if (extra > _shownExtra && visible && !_closing && Theme.motion > 0 && Theme.fastMs > 0) {
            badgePop.stop()
            badge.scale = 0.7
            Theme.startAfterFrame(island, badgePop)
        }
        _shownExtra = extra
    }
    NumberAnimation { id: badgePop; target: badge; property: "scale"; to: 1; duration: Theme.fastMs; easing.type: Easing.OutBack; easing.overshoot: 2.2 }
    onSuppressedChanged: {
        if (suppressed)
            expireAll(plain, false)     // banners are silenced; pending ones go straight to the Control Center list
        sync()
    }
    onDndChanged: sync()                // Focus on: what was waiting goes to the list, a critical one stays up

    Timer {
        id: hideTimer
        interval: island.hasActions ? island.actionTimeoutMs : island.timeoutMs
        onTriggered: {
            const r = island.rowOf(island.currentId)
            if (r >= 0)
                island.src.expire(island.src.index(r, 0))   // moves it to the CC history
            else
                island.sync()
        }
    }

    Item {
        anchors.fill: parent
        HoverHandler {
            onHoveredChanged: hovered ? hideTimer.stop() : hideTimer.restart()
        }
        TapHandler {
            onTapped: (eventPoint) => {
                // a press on one of the action buttons is theirs (their own TapHandler runs that action)
                if (island.hasActions) {
                    const q = actRow.mapFromItem(parent, eventPoint.position.x, eventPoint.position.y)
                    if (actRow.contains(q))
                        return
                }
                const r = island.rowOf(island.currentId)
                if (r < 0)
                    return
                const popups = island.src
                const idx = popups.index(r, 0)
                // with a default action the app opens; without one the click puts it away (into the Control
                // Center list) instead of doing nothing
                if (popups.data(idx, NotificationManager.Notifications.HasDefaultActionRole))
                    popups.invokeDefaultAction(idx, NotificationManager.Notifications.Close)
                else
                    popups.expire(idx)
            }
        }
        Rectangle {
            id: tile
            x: 14
            transform: swapShift
            anchors.verticalCenter: parent.verticalCenter
            width: 36
            height: 36
            radius: Theme.rSm
            color: Theme.buttonBg
            Kirigami.Icon {
                anchors.centerIn: parent
                width: 22
                height: 22
                visible: island.iconSource !== ""
                source: island.iconSource
            }
            Glyph {
                anchors.centerIn: parent
                visible: island.iconSource === ""
                name: "bell"
                size: 16
                color: Theme.text2
            }
        }
        Column {
            id: texts
            transform: swapShift
            anchors.left: tile.right
            anchors.leftMargin: 12
            anchors.right: island.hasActions ? actRow.left : badge.left
            anchors.rightMargin: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Text {
                width: parent.width
                text: island.appName + Tr.t("  ·  지금")
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 11
                color: Theme.text2
            }
            Text {
                width: parent.width
                text: island.summary
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 14
                font.weight: Font.DemiBold
                color: Theme.text1
                textFormat: Text.PlainText
            }
            // With buttons the text column is about 220 px wide: one line cut the Korean question of
            // delay-update-notify ("… 지금 업데이트할…"). Two lines fit the 80 px banner (11 + 14 + 2 × 12 px text).
            Text {
                width: parent.width
                visible: text !== ""
                text: island.bodyText
                wrapMode: island.hasActions ? Text.Wrap : Text.NoWrap
                maximumLineCount: island.hasActions ? 2 : 1
                lineHeight: 0.95
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 12
                color: Theme.text2
                textFormat: Text.PlainText
            }
        }
        // the actions as buttons (bottom right; the "+N" badge keeps the top right)
        Row {
            id: actRow
            visible: island.hasActions
            anchors.right: parent.right
            anchors.rightMargin: 14
            anchors.bottom: parent.bottom
            anchors.bottomMargin: 12
            spacing: 6
            Repeater {
                model: island.actNames.length
                Rectangle {
                    id: actBtn
                    required property int index
                    readonly property bool primary: index === 0
                    width: Math.max(56, actText.implicitWidth + 20)
                    height: 26
                    radius: 13
                    color: primary ? Theme.accent : (actHover.hovered ? Qt.rgba(1, 1, 1, Theme.dark ? 0.18 : 0.6) : Qt.rgba(1, 1, 1, Theme.dark ? 0.10 : 0.4))
                    opacity: actHover.hovered && primary ? 0.88 : 1
                    Text {
                        id: actText
                        anchors.centerIn: parent
                        text: island.actLabels[actBtn.index] || ""
                        font.family: Theme.font
                        font.pixelSize: 12
                        font.weight: Font.DemiBold
                        color: actBtn.primary ? "#FFFFFF" : Theme.text1
                    }
                    HoverHandler { id: actHover }
                    TapHandler {
                        // (the banner's TapHandler leaves a press inside actRow alone)
                        onTapped: {
                            const r = island.rowOf(island.currentId)
                            if (r < 0)
                                return
                            island.src.invokeAction(island.src.index(r, 0), island.actNames[actBtn.index], NotificationManager.Notifications.Close)
                        }
                    }
                }
            }
        }
        Rectangle {
            id: badge
            visible: island.extra > 0
            anchors.right: parent.right
            anchors.rightMargin: 14
            y: 12
            width: Math.max(22, badgeText.implicitWidth + 10)
            height: 16
            radius: 8
            color: Theme.dark ? Qt.rgba(1, 1, 1, 0.16) : Qt.rgba(0, 0, 0, 0.10)
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: "+" + island.extra
                font.family: Theme.font
                font.pixelSize: 11
                font.weight: Font.DemiBold
                color: Theme.text1
            }
        }
    }
}
