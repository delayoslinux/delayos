// 하는 일: 상단 바의 오른쪽 절반 / 작업 표시줄의 상태 영역이에요 (전원, 네트워크, 소리, 배터리, 날짜와 시간).
// 부르는 곳: plasmashell 이 패널 위젯으로 불러요 (layout-templates 의 topbar/taskbar 가 넣어요).
import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import org.kde.plasma.plasmoid
import org.kde.plasma.core as PlasmaCore
import org.kde.plasma.plasma5support as P5Support
import org.kde.kirigami as Kirigami
import org.kde.taskmanager as TaskManager
import org.kde.plasma.private.volume
import org.kde.plasma.networkmanagement as PlasmaNM
import org.kde.bluezqt as BluezQt
import org.kde.notificationmanager as NotificationManager
import org.delayos.shell
import DelayShell as DS
import DelayUI

// Right half of the DelayOS top bar (ui-spec 3.1) or the taskbar tray + clock (3.4).
//  top bar, left -> right: [Delay Engine n] [power] [focus bell] [bluetooth] [(wifi vol battery%)] [date] [time]
//  taskbar / system pill, left -> right: [bell] [vol] [battery] (part "left") | tray icons, 한/A last | [network]
//  [time/date] (part "right"); part "all" (layouts made before 12-12): [bell] [vol] [battery] [network] [time/date]
// The wifi/sound/battery cluster opens the Control Center (org.delayos.controlcenter, Meta+A),
// the date/time opens the calendar (org.delayos.calendar).
PlasmoidItem {
    id: root
    preferredRepresentation: fullRepresentation
    Plasmoid.backgroundHints: PlasmaCore.Types.NoBackground

    readonly property bool taskbar: Plasmoid.configuration.mode === "taskbar"
    // taskbar / pill only: which side of the tray this instance is ("left", "right" or "all": one instance right of it)
    readonly property string part: Plasmoid.configuration.part || "all"
    readonly property bool leftPart: taskbar && part === "left"
    // pill: the Plasma tray keeps empty padding at both ends. The parts reach over it by this much so that
    // volume|first tray icon and 한/A|network are as far apart as two tray icons (VP: even spacing)
    readonly property real joinL: taskbar && part === "left" ? 9 : 0
    readonly property real joinR: taskbar && part === "right" ? 19 : 0
    // pill start: the panel leaves 13 px before the bell, the clock ends 20 px from the other end
    readonly property real padL: taskbar && part === "left" ? 7 : 0
    readonly property bool dark: Kirigami.Theme.backgroundColor.hslLightness < 0.5
    readonly property color fg: dark ? Theme.text1 : "#1F1F23"
    readonly property color fg2: dark ? "#D5D9E0" : "#2A2D33"
    readonly property real glyphSize: taskbar ? 14 : 15
    readonly property color accent: Theme.accent

    // The DelayUI tokens of the whole shell follow the colour scheme (kdeglobals), and the glass
    // desktop theme + window frame follow dark/light (delay-darkmode only switches the colour scheme).
    SystemPalette { id: appPalette }
    readonly property bool schemeDark: appPalette.window.hslLightness < 0.5
    Binding { target: Theme; property: "dark"; value: root.schemeDark }
    Binding { target: Theme; property: "accent"; value: appPalette.highlight }
    onSchemeDarkChanged: lookTimer.restart()
    Timer { id: lookTimer; interval: 300; onTriggered: act.run("/usr/local/bin/delay-shell-layout sync-look") }

    // ---------- data ----------
    // 주의(성능): 이걸 바꾸면 느려져요 — 시계는 1분에 한 번, 분에 맞춰서만 깨어나요. 간격을 줄이면 가만히 있을 때도 CPU 를 써요
    P5Support.DataSource {
        id: timeSrc
        engine: "time"
        connectedSources: ["Local"]
        interval: 60000
        intervalAlignment: P5Support.Types.AlignToMinute
    }
    readonly property date now: (timeSrc.data["Local"] && timeSrc.data["Local"]["DateTime"]) ? timeSrc.data["Local"]["DateTime"] : new Date()

    P5Support.DataSource {
        id: pm
        engine: "powermanagement"
        connectedSources: ["Battery", "AC Adapter", "Power Profiles"]
    }
    readonly property var bat: pm.data["Battery"] || ({})
    readonly property bool hasBattery: !!bat["Has Battery"]
    readonly property int batPercent: bat["Percent"] || 0
    readonly property bool onAC: !!((pm.data["AC Adapter"] || {})["Plugged in"])
    readonly property string profile: (pm.data["Power Profiles"] || {})["Current Profile"] || "balanced"

    readonly property var sink: PreferredDevice.sink
    readonly property bool muted: !sink || sink.muted || sink.volume <= 0
    readonly property real volPercent: sink ? sink.volume / PulseAudio.NormalVolume : 0

    PlasmaNM.NetworkStatus { id: netStatus }
    PlasmaNM.ConnectionIcon { id: connIcon; connectivity: netStatus.connectivity }
    readonly property string netGlyph: {
        var i = connIcon.connectionIcon || ""
        if (i.indexOf("wired") >= 0 || i.indexOf("ethernet") >= 0) return "wired"
        if (i.indexOf("offline") >= 0 || i.indexOf("disconnected") >= 0 || i.indexOf("unavailable") >= 0 || i === "") return "wifi-off"
        return "wifi"
    }

    readonly property bool btOn: BluezQt.Manager.bluetoothOperational

    NotificationManager.Settings { id: notifSettings; live: true }
    readonly property bool dnd: (notifSettings.notificationsInhibitedUntil > now) || notifSettings.notificationsInhibitedByApplication

    readonly property var tasks: DS.WindowTasks      // shared with the other bar (DelayShell/WindowTasks.qml)
    property int winApps: 0
    function recountWin() {
        var ids = {}, n = 0
        for (var i = 0; i < tasks.count; ++i) {
            var idx = tasks.index(i, 0)
            var appId = tasks.data(idx, TaskManager.AbstractTasksModel.AppId)
            if (Apps.isWindowsApp(appId, tasks.data(idx, TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon)) && !ids[appId]) { ids[appId] = 1; n++ }
        }
        winApps = n
    }
    Connections {
        target: tasks
        function onCountChanged() { root.recountWin() }
        // a window's app id can arrive after the row (Wayland sets app_id after the surface is mapped): the
        // count stayed short until the next window opened or closed. Titles change all the time; only an app
        // id / launcher change walks the list again (as GamingPill does).
        // 주의(성능): 이걸 바꾸면 느려져요 — 창 제목은 쉴 새 없이 바뀌어요. 앱 id 나 런처가 바뀔 때만 목록을 다시 세요
        function onDataChanged(topLeft, bottomRight, roles) {
            if (!roles || roles.length === 0 || roles.indexOf(TaskManager.AbstractTasksModel.AppId) >= 0
                    || roles.indexOf(TaskManager.AbstractTasksModel.LauncherUrlWithoutIcon) >= 0)
                root.recountWin()
        }
    }
    Component.onCompleted: { recountWin(); lookTimer.start() }

    Activator { id: act; containment: Plasmoid.containment }
    // a monitor plugged in later gets its own dock / pill / bar (delay-shell-layout screens adds only what a screen
    // lacks). Only the instance in the panel that holds the popups (the primary screen) asks, 2 s after the change.
    Instantiator {
        model: Qt.application.screens
        delegate: QtObject {}
        onObjectAdded: { if (root.part !== "left" && act.find("org.delayos.controlcenter")) screensTimer.restart() }
    }
    Timer { id: screensTimer; interval: 2000; onTriggered: act.run("delay-shell-layout screens >/dev/null 2>&1") }
    readonly property var ccApplet: { if (!Plasmoid.containment) return null; Plasmoid.containment.applets; return act.find("org.delayos.controlcenter") }
    readonly property var calApplet: { if (!Plasmoid.containment) return null; Plasmoid.containment.applets; return act.find("org.delayos.calendar") }
    readonly property bool ccOpen: act.isOpen(ccApplet)
    readonly property bool calOpen: act.isOpen(calApplet)

    // ---------- pieces ----------
    component BarText: Text {
        font.family: Theme.font
        font.pixelSize: Theme.fsBody
        font.weight: Font.Medium
        color: root.fg
        verticalAlignment: Text.AlignVCenter
    }
    // ---------- motion of the status row ----------
    // An indicator that comes or goes (Windows apps running, Bluetooth, 집중 모드), and any button whose
    // width changes (the clock gaining a digit, the battery %): the row is anchored right, so everything left
    // of the change used to jump by its width. Now those buttons slide from where they were (translation,
    // slideMs) and a new indicator fades and springs in at its place (drawn in the same frame at 45 % / 0.85).
    // Nothing moves while idle; motion 0 (게이밍 / 최소 / potato) keeps the old jump. Not armed until the
    // data sources have answered after shell start (the first fill is no change).
    property bool motionArmed: false
    // 셸이 막 켜졌을 때 값이 처음 채워지는 건 변화가 아니에요. 2.5초 뒤부터만 움직임을 켜요
    Timer { interval: 2500; running: true; onTriggered: root.motionArmed = true }
    readonly property bool rowMotion: motionArmed && Theme.motion > 0 && Theme.slideMs > 0
    function shiftLeftOf(item, d) {
        const row = item.parent
        if (!rowMotion || !row || !row.visible || d === 0)
            return
        for (let i = 0; i < row.children.length; i++) {
            const c = row.children[i]
            if (c === item)
                break
            if (c.visible && c.slideFrom)
                c.slideFrom(d)
        }
    }
    component Btn: Rectangle {
        id: btn
        property bool active: false
        property real padX: 8
        // `shown` instead of `visible` for an indicator that comes and goes (the row animates around it)
        property bool shown: true
        visible: shown
        signal clicked()
        default property alias content: inner.data
        implicitWidth: inner.implicitWidth + padX * 2
        height: root.taskbar ? 36 : 24
        radius: Theme.rSm
        color: active ? (root.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(0, 0, 0, 0.08))
                      : (ma.pressed ? (root.dark ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08))
                                    : (ma.containsMouse ? (root.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)) : "transparent"))
        transform: Translate { id: slide }
        // (motions start while the first frame is made: Theme.startAfterFrame)
        function slideFrom(dx) {
            slideAnim.stop()
            slide.x += dx
            Theme.startAfterFrame(Window.window, slideAnim)
        }
        NumberAnimation { id: slideAnim; target: slide; property: "x"; to: 0; duration: Theme.slideMs; easing.type: Easing.OutCubic }
        // the width this button takes in its row (its own + the row spacing when shown)
        readonly property real span: shown ? implicitWidth + (parent ? parent.spacing : 0) : 0
        property real _span: -1
        onSpanChanged: {
            const was = _span
            _span = span
            if (was >= 0)
                root.shiftLeftOf(btn, span - was)
        }
        onShownChanged: {
            if (shown && root.rowMotion && parent && parent.visible) {
                appear.stop()
                btn.opacity = 0.45
                btn.scale = 0.85
                Theme.startAfterFrame(Window.window, appear)
            }
        }
        ParallelAnimation {
            id: appear
            NumberAnimation { target: btn; property: "opacity"; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
            NumberAnimation { target: btn; property: "scale"; to: 1; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring }
        }
        Row {
            id: inner
            anchors.centerIn: parent
            spacing: 14
            // a glyph that comes into a button (Bluetooth next to the bell): fade + spring at its place
            add: Transition {
                enabled: root.rowMotion
                NumberAnimation { property: "opacity"; from: 0.45; to: 1; duration: Theme.swapMs; easing.type: Easing.OutCubic }
                NumberAnimation { property: "scale"; from: 0.8; to: 1; duration: Theme.swapMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring }
            }
        }
        MouseArea { id: ma; anchors.fill: parent; hoverEnabled: true; onClicked: btn.clicked() }
    }
    component BatteryGlyph: Item {
        width: root.glyphSize; height: root.glyphSize
        Glyph { anchors.fill: parent; name: "battery"; size: root.glyphSize; color: root.fg }
        Glyph { anchors.fill: parent; name: "bolt-small"; size: root.glyphSize; color: root.fg; stroke: 1.3; visible: root.onAC }
    }

    fullRepresentation: Item {
        id: full
        // publish the bar top for the popups (ShellBus.barTop); the pill floats 17 px up, the taskbar sits on the edge
        function measureTop() {
            if (!root.taskbar || root.leftPart || !full.Window.window) return
            const t = Math.round(full.Screen.virtualY + full.Screen.height - full.mapToGlobal(0, 0).y)
            if (t > 0 && t < 200) DS.ShellBus.barTop = t
        }
        // once the panel has settled (a floating pill slides into place after it is shown; 1.5 s read it 17 px low)
        Timer { interval: 4000; running: true; onTriggered: full.measureTop() }
        onHeightChanged: measureLater.restart()
        Timer { id: measureLater; interval: 1000; onTriggered: full.measureTop() }
        // margin the panel containment leaves right of this applet (positions are from the screen edge)
        readonly property real rightExtra: { width; Window.width; return Math.max(0, Window.width - mapToItem(null, 0, 0).x - width) }
        Layout.preferredWidth: (root.taskbar ? tbRow.implicitWidth + (root.leftPart ? 0 : (root.joinR > 0 ? 6 : 12)) - root.joinL - root.joinR + root.padL + peekWidth : topRow.implicitWidth + 16 - 8)
        // taskbar: the "show desktop" strip at the very right edge, as on Windows (GitHub issue #1)
        readonly property real peekWidth: root.taskbar && !root.leftPart ? 8 : 0
        Layout.minimumWidth: Layout.preferredWidth
        Layout.fillHeight: true

        // right-click anywhere on the status area: the DelayOS bar menu, not Plasma's applet menu
        BarContextArea { anchors.fill: parent; taskbar: root.taskbar }

        // ======== top bar ========
        Row {
            id: topRow
            visible: !root.taskbar
            anchors.right: parent.right
            anchors.rightMargin: 16 - 8 - full.rightExtra   // the time button carries 8 px of its own padding
            anchors.verticalCenter: parent.verticalCenter
            spacing: 14 - 16                   // neighbouring buttons each carry 8 px padding

            Btn {   // Delay Engine indicator
                shown: root.winApps > 0
                padX: 8
                onClicked: act.run("delay-winengine --settings >/dev/null 2>&1 || true")
                Row {
                    spacing: 4
                    anchors.verticalCenter: parent.verticalCenter
                    Glyph { name: "windows"; size: 13; color: root.accent; anchors.verticalCenter: parent.verticalCenter }
                    BarText { text: root.winApps; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Btn {   // power profile / performance (⚡)
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph {
                    anchors.verticalCenter: parent.verticalCenter
                    name: "zap"; size: root.glyphSize - 1; stroke: 1.4
                    color: root.profile === "performance" ? root.accent : root.fg
                }
            }
            Btn {
                shown: root.dnd || root.btOn
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph { visible: root.dnd; anchors.verticalCenter: parent.verticalCenter; name: "bell"; size: root.glyphSize; color: root.fg }
                Glyph { visible: root.btOn; anchors.verticalCenter: parent.verticalCenter; name: "bluetooth"; size: root.glyphSize; color: root.fg }
            }
            Btn {   // the Control Center cluster
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph { anchors.verticalCenter: parent.verticalCenter; name: root.netGlyph; size: root.glyphSize; color: root.fg }
                Glyph { anchors.verticalCenter: parent.verticalCenter; name: root.muted ? "volume-x" : (root.volPercent < 0.34 ? "volume-low" : "volume"); size: root.glyphSize; color: root.fg }
                Row {
                    visible: root.hasBattery
                    spacing: 5
                    anchors.verticalCenter: parent.verticalCenter
                    BatteryGlyph { anchors.verticalCenter: parent.verticalCenter }
                    BarText { text: root.batPercent + "%"; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Btn {   // date + time -> calendar
                active: root.calOpen
                onClicked: act.toggle("calendar")
                Row {
                    spacing: 12
                    anchors.verticalCenter: parent.verticalCenter
                    BarText { id: dateText; text: Apps.koDate(root.now) }
                    // Hangul comes from the fallback font with other metrics: share the baseline
                    BarText { text: Apps.hhmm(root.now); anchors.baseline: dateText.baseline }
                }
            }
        }

        // ======== taskbar ========
        Row {
            id: tbRow
            visible: root.taskbar
            anchors.right: parent.right
            anchors.rightMargin: root.leftPart ? -root.joinL : 12 - 6 + full.peekWidth - full.rightExtra
            anchors.verticalCenter: parent.verticalCenter
            spacing: 0

            Btn {   // bell -> Control Center: the pill's left end (12-13: the clock is the rightmost item)
                padX: 8
                shown: root.part !== "right"
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph { anchors.verticalCenter: parent.verticalCenter; name: "bell"; size: 14; color: root.dnd ? root.accent : root.fg }
            }
            Btn {   // volume + battery (left of the tray icons in the pill)
                padX: 8
                shown: root.part !== "right"
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph { anchors.verticalCenter: parent.verticalCenter; name: root.muted ? "volume-x" : (root.volPercent < 0.34 ? "volume-low" : "volume"); size: 14; color: root.fg }
                BatteryGlyph { visible: root.hasBattery; anchors.verticalCenter: parent.verticalCenter }
            }
            Btn {   // network, right next to the clock (the tray's last icon, 한/A, is left of it)
                padX: 8
                shown: !root.leftPart
                active: root.ccOpen
                onClicked: act.toggle("controlcenter", root)
                Glyph { anchors.verticalCenter: parent.verticalCenter; name: root.netGlyph; size: 14; color: root.fg }
            }
            Btn {
                padX: 6
                shown: !root.leftPart
                active: root.calOpen
                onClicked: act.toggle("calendar")
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    BarText { anchors.right: parent.right; text: Apps.hhmm(root.now); font.pixelSize: Theme.fsSmall; font.weight: Font.Normal }
                    BarText { anchors.right: parent.right; text: Apps.isoDate(root.now); font.pixelSize: Theme.fsSmall; font.weight: Font.Normal }
                }
            }
        }
        // show desktop: a click on the last pixels of the bar (the screen corner) minimises every window, a
        // second click brings them back (KWin's "Show Desktop"); a thin line marks it while the pointer is on it
        MouseArea {
            visible: root.taskbar && !root.leftPart
            anchors.right: parent.right
            anchors.rightMargin: -full.rightExtra
            width: full.peekWidth + full.rightExtra
            height: parent.height
            hoverEnabled: true
            acceptedButtons: Qt.LeftButton
            onClicked: act.run("qdbus6 org.kde.kglobalaccel /component/kwin org.kde.kglobalaccel.Component.invokeShortcut 'Show Desktop'")
            Rectangle {
                visible: parent.containsMouse
                x: 0; width: 1
                anchors.verticalCenter: parent.verticalCenter
                height: parent.height * 0.55
                color: root.fg; opacity: 0.45
            }
        }
    }
}
