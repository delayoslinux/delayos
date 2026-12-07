// 하는 일: 제어 센터 패널이에요 (Wi-Fi, Bluetooth, 다크 모드, 집중 모드, 전원 모드, 밝기, 소리, 데스크톱, 알림 목록, 배터리).
// 부르는 곳: plasmoids/org.delayos.controlcenter/contents/ui/main.qml (LazyPopup).
import QtQuick
import org.kde.kirigami as Kirigami
import org.kde.plasma.networkmanagement as PlasmaNM
import org.kde.bluezqt as BluezQt
import org.kde.plasma.private.volume as Vol
import org.kde.plasma.private.brightnesscontrolplugin as Bright
import org.kde.taskmanager as TaskManager
import org.kde.plasma.plasma5support as P5Support
import DelayUI
import DelayShell

// §6.1 layout: 344 px wide, padding 12, gap 11; toggle block, display, sound, buttons,
// desktops, notifications, battery. Height follows the content, then scrolls.
PopupWindow {
    id: cc
    panelWidth: 344
    panelHeight: Math.min(maxHeight, content.implicitHeight + 24)
    property int maxHeight: 1000
    radius: Theme.rPopup

    property bool dndOn: false
    signal toggleDnd()
    property var history: null          // the notification history model (made in main.qml, see there)

    readonly property color tile: Theme.glassTile
    readonly property color onFill: Theme.accent
    readonly property color onGlyph: Theme.textOnAccent     // (was a fixed dark brown, left from an earlier orange accent: 4.1:1 on the blue)
    readonly property color offFill: Theme.dark ? Qt.rgba(1, 1, 1, 0.14) : "#D7D7DC"

    onAboutToShow: {
        soundList.expanded = false; pending = ""
        // the two status helpers (nmcli, delay-perfmode get) are started after the panel's first frames: each
        // start forks a process on this (the GUI) thread, which held the first frame back. The panel shows
        // the last known state meanwhile (both also follow live changes: NetworkStatus, PerfModeSync).
        statusLater.restart()
        // tiles rise in one after the other (translation only; the first frame already shows them)
        reveal.stop()
        openT = Theme.motion > 0 ? 0 : 1
        if (Theme.motion > 0) reveal.start()
    }
    property real openT: 1
    // 주의(성능): 이걸 바꾸면 느려져요 — nmcli 같은 프로세스를 여는 순간 바로 띄우면 GUI 스레드가 fork 하느라 첫 프레임이 늦어요
    Timer { id: statusLater; interval: 60; onTriggered: { net.refresh(); cc.perfRefresh() } }
    NumberAnimation { id: reveal; target: cc; property: "openT"; from: 0; to: 1; duration: Theme.ms(220); easing.type: Easing.OutCubic }
    // n-th tile from the top: starts 8 px lower and rises, 25 ms after the one above it (translation only:
    // an opacity below 1 on six blocks cost about 1 ms on the first frame of every open, measured)
    // 주의(성능): 이걸 바꾸면 느려져요 — 타일은 위치(y)만 움직여요. 투명도를 같이 쓰면 열 때마다 첫 프레임이 약 1 ms 늦어요 (측정)
    function revealLift(n) { return openT >= 1 ? 0 : 8 * (1 - Math.max(0, Math.min(1, openT * 1.6 - n * 0.1))) }

    Runner { id: runner }
    function run(cmd) { runner.exec(cmd) }
    function runAndClose(cmd) { runner.exec(cmd); cc.close() }
    function launchAndClose(cmd) { runner.launch(cmd); cc.close() }     // windows (kcmshell6): detached, see Runner

    // ------------------------------------------------------------ network (plasma-nm)
    PlasmaNM.EnabledConnections { id: enabledConnections }
    PlasmaNM.Handler { id: nmHandler }
    PlasmaNM.NetworkStatus { id: nmStatus; onActiveConnectionsChanged: net.refresh() }
    QtObject {
        id: net
        property string kind: ""      // "wifi" | "ethernet" | ""
        property string name: ""
        property bool wifiHw: true
        function refresh() { runner.exec(net.cmd) }
        readonly property string cmd: "nmcli -t -f TYPE,NAME connection show --active; echo HW:$(nmcli -t -f WIFI-HW general)"
    }
    Connections {
        target: runner
        function onFinished(cmd, code, out) {
            if (cmd !== net.cmd) return
            let kind = "", name = ""
            for (const line of out.split("\n")) {
                if (line.startsWith("HW:")) { net.wifiHw = line.indexOf("missing") < 0; continue }
                const i = line.indexOf(":")
                if (i < 0) continue
                const t = line.substring(0, i), n = line.substring(i + 1).replace(/\\:/g, ":")
                if (t.indexOf("wireless") >= 0) { kind = "wifi"; name = n; break }
                if (t.indexOf("ethernet") >= 0 && !kind) { kind = "ethernet"; name = n }
            }
            net.kind = kind
            net.name = name
        }
    }
    readonly property bool wifiHw: enabledConnections.wirelessHwEnabled && net.wifiHw
    readonly property bool wifiOn: enabledConnections.wirelessEnabled && wifiHw
    readonly property bool wired: net.kind === "ethernet"

    // ------------------------------------------------------------ bluetooth (BluezQt)
    readonly property bool btAvailable: BluezQt.Manager.usableAdapter !== null || BluezQt.Manager.adapters.length > 0
    readonly property bool btOn: BluezQt.Manager.bluetoothOperational
    function toggleBluetooth() {
        const enable = !btOn
        BluezQt.Manager.bluetoothBlocked = !enable
        for (const a of BluezQt.Manager.adapters)
            a.powered = enable
    }

    // ------------------------------------------------------------ power mode (delay-perfmode)
    // 최고 성능 / 균형 / 절전 (round 17). 게임 모드 is its own switch on the same tile (Win+G, delay-gamemode).
    // A click asks first (the confirmation card lists what changes); 전환 sets Theme.perfMode in the same frame
    // (chip, opaque glass) and the script does the rest in the background.
    readonly property string mode: PerfModes.canon(Theme.perfMode)
    property bool gameOn: false
    property string pending: ""          // the mode the confirmation card asks about ("" = no card)
    property int perfSeq: 0
    // the executable engine runs a source only once while it is connected: make every call unique
    function perfRefresh() { runner.exec("/usr/local/bin/delay-perfmode get #" + (++perfSeq)); gameRefresh() }
    function gameRefresh() { runner.exec("/usr/local/bin/delay-gamemode status #" + (++perfSeq)) }
    function toggleGame() {
        gameOn = !gameOn                 // the tile at once; the status read after the switch corrects it
        runner.exec("/usr/local/bin/delay-gamemode " + (gameOn ? "on" : "off") + "; /usr/local/bin/delay-gamemode status #" + (++perfSeq))
    }
    function askMode(m) { pending = (m === mode) ? "" : m }
    function setMode(m) {
        pending = ""
        if (m === mode) return
        Theme.perfMode = m
        runner.exec("/usr/local/bin/delay-perfmode set " + m + " #" + (++perfSeq))
    }
    Connections {
        target: runner
        function onFinished(cmd, code, out) {
            if (cmd.indexOf("delay-gamemode status") >= 0) {
                const l = out.trim().split("\n")
                cc.gameOn = l[l.length - 1] === "on"
                return
            }
            if (cmd.indexOf("delay-perfmode get") < 0) return
            const m = PerfModes.canon(out.trim().split("\n")[0])
            if (Theme.perfMode !== m) Theme.perfMode = m
        }
    }

    // ------------------------------------------------------------ dark mode
    readonly property bool darkOn: Theme.dark

    // ------------------------------------------------------------ sound (plasma-pa)
    readonly property var sink: Vol.PreferredDevice.sink
    readonly property real normalVolume: 65536
    Vol.SinkModel { id: sinks }

    // ------------------------------------------------------------ brightness (PowerDevil)
    Bright.ScreenBrightnessControl { id: brightness }
    Instantiator {
        id: firstDisplay
        model: brightness.isBrightnessAvailable ? brightness.displays : null
        delegate: QtObject {
            required property int index
            required property string displayName
            required property int brightness
            required property int maxBrightness
        }
    }
    readonly property var display: firstDisplay.count > 0 ? firstDisplay.objectAt(0) : null

    // ------------------------------------------------------------ virtual desktops (KWin)
    TaskManager.VirtualDesktopInfo { id: vdi }

    // ------------------------------------------------------------ battery
    P5Support.DataSource {
        id: pm
        engine: "powermanagement"
        connectedSources: ["Battery"]
    }
    readonly property bool hasBattery: pm.data["Battery"] ? !!pm.data["Battery"]["Has Battery"] : false

    // ============================================================ UI
    // On/off circle: the accent fill and the dark glyph cross-fade in (opacity only), the circle dips on press.
    // The state shows in the frame after the click; the fade runs from there.
    component ToggleCircle: Item {
        id: circle
        property bool on: false
        property string glyph
        property bool enabledState: true
        signal toggled()
        width: 34
        height: 34
        opacity: enabledState || on ? 1 : 0.6
        scale: circleMouse.pressed ? 0.9 : 1
        Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
        Rectangle { anchors.fill: parent; radius: height / 2; color: cc.offFill }
        Rectangle {
            anchors.fill: parent
            radius: height / 2
            color: cc.onFill
            opacity: circle.on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.OutCubic } }
        }
        // one glyph (an icon item is the costly part of a tile): its colour switches with the state
        // 주의(성능): 이걸 바꾸면 느려져요 — 타일에서 제일 비싼 게 아이콘 항목이에요. 켬/끔 두 개를 두지 말고 하나의 색만 바꿔요
        Glyph {
            anchors.centerIn: parent
            name: circle.glyph
            size: 16
            color: circle.on ? cc.onGlyph : Theme.text1
        }
        MouseArea {
            id: circleMouse
            anchors.fill: parent
            enabled: circle.enabledState
            cursorShape: Qt.PointingHandCursor
            onClicked: circle.toggled()
        }
    }
    component ToggleRow: Item {
        id: tr
        property alias on: circ.on
        property alias glyph: circ.glyph
        property alias enabledState: circ.enabledState
        property string title
        property string status
        signal toggled()
        signal details()
        height: 34
        ToggleCircle { id: circ; anchors.verticalCenter: parent.verticalCenter; onToggled: tr.toggled() }
        Column {
            anchors.left: circ.right
            anchors.leftMargin: 10
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            Text {
                width: parent.width
                text: tr.title
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 13
                font.weight: Font.DemiBold
                color: Theme.text1
            }
            Text {
                width: parent.width
                text: tr.status
                elide: Text.ElideRight
                font.family: Theme.font
                font.pixelSize: 11
                color: Theme.text2
            }
        }
        MouseArea {
            x: circ.width
            width: parent.width - circ.width
            height: parent.height
            onClicked: tr.details()
        }
    }
    // glass tile; the hover tint fades in as a layer (opacity), nothing is re-laid out
    component Tile: Rectangle {
        radius: Theme.rTile
        color: cc.tile
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.hover
            opacity: hover.hovered ? 1 : 0
            Behavior on opacity { id: inst1; NumberAnimation { duration: inst1.targetValue > 0 ? 0 : Theme.fastMs } }   // on at once, fades out
        }
        HoverHandler { id: hover }
    }
    // pill button of the confirmation card
    component PillButton: Rectangle {
        id: pb
        property string text
        property bool accent: false
        signal clicked()
        width: Math.max(76, label.implicitWidth + 32)
        height: 32
        radius: height / 2
        color: accent ? Theme.accent : Theme.buttonBg
        scale: pbMouse.pressed ? 0.95 : 1
        Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.OutCubic } }
        Rectangle {
            anchors.fill: parent
            radius: parent.radius
            color: Theme.hover
            opacity: pbMouse.containsMouse ? 1 : 0
            Behavior on opacity { id: inst2; NumberAnimation { duration: inst2.targetValue > 0 ? 0 : Theme.fastMs } }   // on at once, fades out
        }
        Text {
            id: label
            anchors.centerIn: parent
            text: pb.text
            font.family: Theme.font
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: pb.accent ? Theme.textOnAccent : Theme.text1
        }
        MouseArea { id: pbMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pb.clicked() }
    }
    component SliderCard: Tile {
        id: sc
        property string title
        property string valueText
        property real value: 0          // 0..1, from the backend
        property string glyph
        signal moved(real v)            // backend write: at most one per 30 ms, the last value always
        signal glyphClicked()
        property bool glyphButton: false  // the glyph at the left end is a button (소리: mute) wherever the fill is
        signal titleClicked()
        width: 322
        height: 75

        // Drag, wheel and keys only move a local value: the fill, the bubble and the % follow it in the frame
        // after the input, 1:1, with no animation. The backend value (a round trip through PowerDevil or
        // PulseAudio, and its change notices) is ignored while the local value is held, and taken again once
        // the backend has caught up (or 500 ms after the last input).
        property real local: 0
        property bool holding: false
        readonly property real shown: holding ? local : value
        readonly property string shownText: holding ? Math.round(local * 100) + "%" : valueText
        property real _sent: -1
        function setLocal(v) {
            local = Math.max(0, Math.min(1, v))
            holding = true
            release.stop()
            if (!writer.running) { _send(); writer.start() }      // leading edge at once, then one per tick
        }
        function _send() { if (Math.abs(local - _sent) > 0.0005) { _sent = local; sc.moved(local) } }
        function finish() { _send(); writer.stop(); release.restart() }
        // single writer: one backend write per tick with the newest value; nothing is queued
        // 주의(성능): 이걸 바꾸면 느려져요 — 밝기/소리 쓰기는 30 ms 에 한 번, 가장 새 값만 보내요. 움직일 때마다 보내면 밀려서 끊겨요
        Timer { id: writer; interval: 30; repeat: true; onTriggered: { sc._send(); if (!trackMouse.pressed) { stop(); sc.finish() } } }
        Timer { id: release; interval: 500; onTriggered: { sc.holding = false; sc._sent = -1 } }
        onValueChanged: if (holding && !trackMouse.pressed && !writer.running && Math.abs(value - local) < 0.011) { release.stop(); holding = false; _sent = -1 }
        Keys.onLeftPressed: setLocal(shown - 0.05)
        Keys.onRightPressed: setLocal(shown + 0.05)
        Keys.onReleased: event => { if (event.key === Qt.Key_Left || event.key === Qt.Key_Right) finish() }
        Keys.onEscapePressed: { if (cc.pending !== "") cc.pending = ""; else cc.close() }
        Text {
            x: 12; y: 12
            text: sc.title
            font.family: Theme.font
            font.pixelSize: 13
            font.weight: Font.DemiBold
            color: Theme.text1
            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: sc.titleClicked() }
        }
        Text {
            anchors.right: parent.right
            anchors.rightMargin: 12
            y: 13
            text: sc.shownText
            font.family: Theme.font
            font.pixelSize: 12
            color: Theme.text2
        }
        Rectangle {
            id: track
            x: 11
            y: 37
            width: 300
            height: 28
            radius: 14
            color: Theme.dark ? Qt.rgba(1, 1, 1, 0.10) : "#C6C6CC"
            Rectangle {
                id: fill
                height: parent.height
                radius: 14
                width: Math.max(28, Math.round(sc.shown * parent.width))
                color: "#E4E4E8"
            }
            Glyph {
                x: 7
                anchors.verticalCenter: parent.verticalCenter
                name: sc.glyph
                size: 14
                color: "#3C3C41"
            }
            // value bubble over the end of the fill while the pointer is down: on and off at once (no fade or spring
            // while dragging), follows the pointer with x only
            Rectangle {
                id: bubble
                readonly property real endX: Math.max(28, Math.round(sc.shown * track.width))
                width: Math.max(38, bubbleText.implicitWidth + 16)
                height: 22
                radius: height / 2
                y: -height - 6
                x: Math.max(-6, Math.min(track.width - width + 6, endX - width / 2))
                color: Theme.dark ? "#E4E4E8" : "#2D2D31"
                visible: trackMouse.pressed
                Text {
                    id: bubbleText
                    anchors.centerIn: parent
                    text: Math.round(sc.shown * 100)
                    font.family: Theme.font
                    font.pixelSize: 12
                    font.weight: Font.DemiBold
                    color: Theme.dark ? "#14161C" : "#F7F7F8"
                }
            }
            MouseArea {
                id: trackMouse
                anchors.fill: parent
                preventStealing: true
                property bool glyphPress: false
                onPressed: mouse => {
                    // before: only while the fill was under 28 px, so a click on the speaker at normal volume set ~3 %
                    glyphPress = mouse.x < 28 && (sc.glyphButton || sc.shown * width <= 28)
                    if (glyphPress) { sc.glyphClicked(); return }
                    sc.forceActiveFocus()
                    sc.setLocal(mouse.x / width)
                }
                onPositionChanged: mouse => { if (pressed && !glyphPress) sc.setLocal(mouse.x / width) }
                onReleased: if (!glyphPress) sc.finish()
                onCanceled: if (!glyphPress) sc.finish()
                // wheel: a notch is 5 %, smooth (touchpad) scrolling moves in proportion
                onWheel: wheel => sc.setLocal(sc.shown + wheel.angleDelta.y / 120 * 0.05)
            }
        }
    }
    component SquareButton: Tile {
        id: sb
        property string glyph
        property string label
        signal clicked()
        width: 72
        height: 69
        scale: sbMouse.pressed ? 0.94 : 1
        Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
        Glyph { anchors.horizontalCenter: parent.horizontalCenter; y: 15; name: sb.glyph; size: 18 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: 43
            text: sb.label
            font.family: Theme.font
            font.pixelSize: 12
            color: Theme.text1
        }
        MouseArea { id: sbMouse; anchors.fill: parent; onClicked: sb.clicked() }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 12
        contentHeight: content.implicitHeight
        interactive: contentHeight > height
        clip: true
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: content
            width: 322
            spacing: 11

            // 1. toggle block
            Item {
                width: 322
                height: 150
                transform: Translate { y: cc.revealLift(0) }
                Tile {
                    width: 155
                    height: 150
                    ToggleRow {
                        x: 11; y: 27
                        width: 135
                        // Wired PC: the tile is the connection in use ("이더넷", lit). Its circle still switches
                        // Wi-Fi where there is an adapter, so the status line says what a click changed
                        // ("연결됨 · Wi-Fi 끔"); before, the click switched Wi-Fi with nothing on screen moving.
                        // Without a Wi-Fi adapter the circle does nothing and the text opens the settings.
                        title: cc.wired ? Tr.t("이더넷") : "Wi-Fi"
                        status: cc.wired ? (cc.wifiHw ? (cc.wifiOn ? Tr.t("연결됨 · Wi-Fi 켬") : Tr.t("연결됨 · Wi-Fi 끔")) : Tr.t("연결됨"))
                              : !cc.wifiHw ? Tr.t("사용할 수 없음")
                              : !cc.wifiOn ? Tr.t("끔")
                              : (net.kind === "wifi" ? net.name : Tr.t("연결 안 됨"))
                        glyph: cc.wired ? "ethernet" : (cc.wifiOn ? "wifi" : "wifi-off")
                        on: cc.wifiOn || cc.wired
                        enabledState: cc.wifiHw
                        onToggled: nmHandler.enableWireless(!enabledConnections.wirelessEnabled)
                        onDetails: cc.launchAndClose("kcmshell6 kcm_networkmanagement")
                    }
                    ToggleRow {
                        x: 11; y: 89
                        width: 135
                        title: "Bluetooth"
                        status: !cc.btAvailable ? Tr.t("사용할 수 없음") : (cc.btOn ? Tr.t("켬") : Tr.t("끔"))
                        glyph: cc.btAvailable && cc.btOn ? "bluetooth" : "bluetooth-off"
                        on: cc.btAvailable && cc.btOn
                        enabledState: cc.btAvailable
                        onToggled: cc.toggleBluetooth()
                        onDetails: cc.launchAndClose("kcmshell6 kcm_bluetooth")
                    }
                }
                Tile {
                    x: 167
                    width: 155
                    height: 70
                    ToggleRow {
                        x: 11; anchors.verticalCenter: parent.verticalCenter
                        width: 135
                        title: Tr.t("다크 모드")
                        status: cc.darkOn ? Tr.t("켬") : Tr.t("끔")
                        glyph: "contrast"
                        on: cc.darkOn
                        onToggled: cc.run("delay-darkmode toggle")
                        onDetails: cc.run("delay-darkmode toggle")
                    }
                }
                Tile {
                    x: 167
                    y: 80
                    width: 155
                    height: 70
                    ToggleRow {
                        x: 11; anchors.verticalCenter: parent.verticalCenter
                        width: 135
                        title: Tr.t("집중 모드")
                        status: cc.dndOn ? Tr.t("방해 금지") : Tr.t("끔")
                        glyph: cc.dndOn ? "bell-filled" : "bell"
                        on: cc.dndOn
                        onToggled: cc.toggleDnd()
                        onDetails: cc.toggleDnd()
                    }
                }
            }

            // 1b. power mode chip (최고 성능 / 균형 / 절전) and the 게임 모드 switch under it
            Tile {
                id: modeTile
                width: 322
                height: 126
                transform: Translate { y: cc.revealLift(1) }
                Text {
                    x: 12; y: 11
                    text: Tr.t("전원 모드")
                    font.family: Theme.font
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: Theme.text1
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    y: 12
                    text: PerfModes.find(cc.mode).short
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: Theme.text2
                }
                Item {
                    id: chips
                    x: 8; y: 38
                    width: 306; height: 36
                    readonly property real segW: width / PerfModes.modes.length
                    Rectangle { anchors.fill: parent; radius: height / 2; color: Theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05) }
                    // the selection is one pill that slides to the mode (translation only, spring-like ease-out)
                    Rectangle {
                        width: chips.segW
                        height: chips.height
                        radius: height / 2
                        color: cc.onFill
                        x: PerfModes.index(cc.mode) * chips.segW
                        Behavior on x { NumberAnimation { duration: Theme.toggleMs; easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring } }
                    }
                    Repeater {
                        model: PerfModes.modes
                        delegate: Item {
                            id: seg
                            required property var modelData
                            required property int index
                            readonly property bool active: modelData.id === cc.mode
                            x: index * chips.segW
                            width: chips.segW
                            height: chips.height
                            scale: segMouse.pressed ? 0.93 : 1
                            Behavior on scale { NumberAnimation { duration: Theme.pressMs; easing.type: Easing.OutCubic } }
                            Rectangle {
                                anchors.fill: parent
                                radius: height / 2
                                color: Theme.hover
                                opacity: segMouse.containsMouse && !seg.active ? 1 : 0
                                Behavior on opacity { id: inst4; NumberAnimation { duration: inst4.targetValue > 0 ? 0 : Theme.fastMs } }   // on at once, fades out
                            }
                            // names only: the Control Center opened 1 to 2 ms later with the mode chip (A/B); icon items are the
                            // costly part, so the glyph is only on the confirmation card
                            // the tile is 322 px wide in every language: a long name ("Best performance") gets two
                            // lines or a smaller size inside its part instead of running past the pill
                            // 주의(성능): 이걸 바꾸면 느려져요 — 모드 칩에는 글자만 둬요. 아이콘을 넣으면 제어 센터가 1~2 ms 늦게 열려요 (A/B 측정)
                            Text {
                                    anchors.centerIn: parent
                                    width: parent.width - 12
                                    height: parent.height - 4
                                    horizontalAlignment: Text.AlignHCenter
                                    verticalAlignment: Text.AlignVCenter
                                    wrapMode: Text.WordWrap
                                    maximumLineCount: 2
                                    fontSizeMode: Text.Fit
                                    minimumPixelSize: 9
                                    lineHeight: 0.92
                                    text: seg.modelData.name
                                    font.family: Theme.font
                                    font.pixelSize: 12
                                    font.weight: Font.DemiBold
                                    color: seg.active ? cc.onGlyph : Theme.text1
                                }
                            MouseArea {
                                id: segMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                cursorShape: Qt.PointingHandCursor
                                onClicked: cc.askMode(seg.modelData.id)
                            }
                        }
                    }
                }
                // 게임 모드: its own switch (was the "게이밍" pill in the taskbar before round 17)
                ToggleRow {
                    x: 11; y: 84
                    width: 300
                    title: Tr.t("게임 모드")
                    status: cc.gameOn ? Tr.t("켬 · Win+G") : Tr.t("끔 · Win+G")
                    glyph: "gamepad"
                    on: cc.gameOn
                    onToggled: cc.toggleGame()
                    onDetails: cc.launchAndClose("delay-settings power")
                }
            }

            // 2. display (only with a controllable backlight)
            SliderCard {
                transform: Translate { y: cc.revealLift(2) }
                visible: cc.display !== null
                title: Tr.t("디스플레이")
                glyph: "sun"
                value: cc.display ? cc.display.brightness / Math.max(1, cc.display.maxBrightness) : 0
                valueText: Math.round(value * 100) + "%"
                onMoved: v => { if (cc.display) brightness.setBrightness(cc.display.displayName, Math.max(1, Math.round(v * cc.display.maxBrightness))) }
            }

            // 3. sound
            SliderCard {
                id: soundCard
                transform: Translate { y: cc.revealLift(3) }
                visible: cc.sink !== null
                title: Tr.t("소리")
                glyph: !cc.sink || cc.sink.muted || value === 0 ? "volume-x" : "volume"
                value: cc.sink ? Math.min(1, cc.sink.volume / cc.normalVolume) : 0
                valueText: !cc.sink ? "" : (cc.sink.muted ? Tr.t("음소거") : Math.round(cc.sink.volume / cc.normalVolume * 100) + "%")
                onMoved: v => {
                    if (!cc.sink) return
                    cc.sink.volume = Math.round(v * cc.normalVolume)
                    if (cc.sink.muted && v > 0) cc.sink.muted = false
                }
                glyphButton: true
                onGlyphClicked: if (cc.sink) cc.sink.muted = !cc.sink.muted
                onTitleClicked: soundList.expanded = !soundList.expanded
            }
            // output device list (click on "소리")
            Column {
                id: soundList
                property bool expanded: false
                visible: expanded && sinks.count > 1
                width: 322
                spacing: 2
                Repeater {
                    model: sinks
                    delegate: Rectangle {
                        required property var model
                        width: 322
                        height: 34
                        radius: Theme.rSm
                        color: "transparent"
                        Rectangle {
                            anchors.fill: parent
                            radius: parent.radius
                            color: Theme.hoverStrong
                            opacity: rowMouse.containsMouse ? 1 : 0
                            Behavior on opacity { id: inst5; NumberAnimation { duration: inst5.targetValue > 0 ? 0 : Theme.fastMs } }   // on at once, fades out
                        }
                        Glyph {
                            x: 10
                            anchors.verticalCenter: parent.verticalCenter
                            name: "speaker"
                            size: 14
                            color: model.Default ? Theme.accent : Theme.text2
                        }
                        Text {
                            x: 34
                            width: parent.width - 44
                            anchors.verticalCenter: parent.verticalCenter
                            text: model.Description || ""
                            elide: Text.ElideRight
                            font.family: Theme.font
                            font.pixelSize: 12
                            color: Theme.text1
                        }
                        MouseArea {
                            id: rowMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: { model.PulseObject.default = true; soundList.expanded = false }
                        }
                    }
                }
            }

            // 4. buttons
            Row {
                spacing: 11
                transform: Translate { y: cc.revealLift(4) }
                SquareButton { glyph: "scan"; label: Tr.t("캡처"); onClicked: { AppLaunch.launch("snip"); cc.close() } }
                SquareButton { glyph: "settings"; label: Tr.t("설정"); onClicked: { AppLaunch.launch("settings"); cc.close() } }
                SquareButton { glyph: "lock"; label: Tr.t("잠금"); onClicked: cc.runAndClose("loginctl lock-session") }
                SquareButton {
                    id: powerButton
                    glyph: "power"
                    label: Tr.t("전원")
                    onClicked: {
                        const p = powerButton.mapToItem(null, powerButton.width, powerButton.height)
                        powerMenu.openAt(cc.x + p.x, cc.y + p.y + 6, false)
                    }
                }
            }

            // 5. desktops
            Tile {
                width: 322
                height: 57
                transform: Translate { y: cc.revealLift(5) }
                Text {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: Tr.t("데스크톱")
                    font.family: Theme.font
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: Theme.text1
                }
                Row {
                    anchors.right: parent.right
                    anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Repeater {
                        model: vdi.numberOfDesktops > 1 ? vdi.desktopIds : []
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool current: modelData === vdi.currentDesktop
                            width: 30
                            height: 26
                            radius: Theme.rSm
                            color: current ? Theme.accent : (chipMouse.containsMouse ? Theme.pressed : Theme.buttonBg)
                            Text {
                                anchors.centerIn: parent
                                text: index + 1
                                font.family: Theme.font
                                font.pixelSize: 12
                                font.weight: Font.DemiBold
                                color: parent.current ? cc.onGlyph : Theme.text1
                            }
                            MouseArea {
                                id: chipMouse
                                anchors.fill: parent
                                hoverEnabled: true
                                acceptedButtons: Qt.LeftButton | Qt.MiddleButton
                                onClicked: mouse => {
                                    if (mouse.button === Qt.MiddleButton)
                                        cc.run("qdbus6 org.kde.KWin /VirtualDesktopManager org.kde.KWin.VirtualDesktopManager.removeDesktop " + runner.q(modelData))
                                    else
                                        vdi.requestActivate(modelData)
                                }
                            }
                        }
                    }
                    Rectangle {
                        width: 26
                        height: 26
                        radius: Theme.rSm
                        color: plusMouse.containsMouse ? Theme.hoverStrong : "transparent"
                        Glyph { anchors.centerIn: parent; name: "plus"; size: 16; color: Theme.text2 }
                        MouseArea {
                            id: plusMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: cc.run("qdbus6 org.kde.KWin /VirtualDesktopManager org.kde.KWin.VirtualDesktopManager.createDesktop "
                                              + vdi.numberOfDesktops + " " + runner.q(Tr.t("데스크톱 %1").replace("%1", vdi.numberOfDesktops + 1)))
                        }
                    }
                }
            }

            // 6. notifications
            NotificationList { id: notifList; width: 322; history: cc.history }

            // 7. battery
            Tile {
                visible: cc.hasBattery
                width: 322
                height: 50
                readonly property var b: pm.data["Battery"] || {}
                Glyph {
                    x: 12
                    anchors.verticalCenter: parent.verticalCenter
                    name: parent.b["State"] === "Charging" ? "battery-charging" : "battery"
                    size: 16
                }
                Text {
                    x: 36
                    anchors.verticalCenter: parent.verticalCenter
                    text: Tr.t("배터리")
                    font.family: Theme.font
                    font.pixelSize: 13
                    font.weight: Font.DemiBold
                    color: Theme.text1
                }
                Text {
                    anchors.right: parent.right
                    anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property string st: parent.b["State"] || ""
                    text: (parent.b["Percent"] || 0) + "%  ·  " + (st === "Charging" ? Tr.t("충전 중") : st === "FullyCharged" ? Tr.t("완전히 충전됨") : st === "NoCharge" ? Tr.t("충전 안 함") : Tr.t("배터리 사용 중"))
                    font.family: Theme.font
                    font.pixelSize: 12
                    color: Theme.text2
                }
            }
        }
    }

    Item {
        anchors.fill: parent
        focus: true
        // Esc closes the confirmation card first, Enter confirms it
        Keys.onEscapePressed: { if (cc.pending !== "") cc.pending = ""; else cc.close() }
        Keys.onReturnPressed: if (cc.pending !== "") cc.setMode(cc.pending)
        Keys.onEnterPressed: if (cc.pending !== "") cc.setMode(cc.pending)
    }

    // ------------------------------------------------------------ confirmation card (performance mode)
    // Rises from the bottom of the panel over a dim layer: what the mode changes, 취소 / 전환. It is in place
    // and readable from the first frame (60 % opacity, 14 px low) and settles in 180 ms.
    Item {
        id: confirm
        anchors.fill: parent
        z: 10
        visible: false
        property string shownMode: ""
        readonly property var info: PerfModes.find(shownMode)
        Connections {
            target: cc
            function onPendingChanged() {
                if (cc.pending !== "") {
                    confirm.shownMode = cc.pending
                    confirmOut.stop()
                    confirm.visible = true
                    confirmIn.restart()
                } else if (confirm.visible) {
                    confirmIn.stop()
                    confirmOut.restart()
                }
            }
        }
        ParallelAnimation {
            id: confirmIn
            NumberAnimation { target: confirmScrim; property: "opacity"; from: 0.4; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
            NumberAnimation { target: confirmCard; property: "opacity"; from: 0.6; to: 1; duration: Theme.ms(180); easing.type: Easing.OutCubic }
            NumberAnimation { target: cardShift; property: "y"; from: 14; to: 0; duration: Theme.ms(200); easing.type: Easing.BezierSpline; easing.bezierCurve: Theme.easeSpring }
        }
        SequentialAnimation {
            id: confirmOut
            ParallelAnimation {
                NumberAnimation { target: confirmScrim; property: "opacity"; to: 0; duration: Theme.ms(120) }
                NumberAnimation { target: confirmCard; property: "opacity"; to: 0; duration: Theme.ms(120) }
                NumberAnimation { target: cardShift; property: "y"; to: 10; duration: Theme.ms(120) }
            }
            ScriptAction { script: confirm.visible = false }
        }
        Rectangle {
            id: confirmScrim
            anchors.fill: parent
            radius: cc.radius
            color: Theme.dark ? Qt.rgba(0, 0, 0, 0.45) : Qt.rgba(0, 0, 0, 0.22)
            MouseArea { anchors.fill: parent; onClicked: cc.pending = "" }
        }
        Rectangle {
            id: confirmCard
            x: 12
            width: parent.width - 24
            height: cardCol.implicitHeight + 32
            y: parent.height - height - 12
            radius: Theme.rLg
            color: Theme.dark ? "#1B1E27" : "#FFFFFF"
            border.width: 1
            border.color: Theme.rim
            transform: Translate { id: cardShift }
            MouseArea { anchors.fill: parent }      // clicks on the card do not reach the dim layer
            Column {
                id: cardCol
                x: 16; y: 16
                width: parent.width - 32
                spacing: 12
                Row {
                    spacing: 12
                    Rectangle {
                        width: 36; height: 36; radius: height / 2
                        color: cc.onFill
                        Glyph { anchors.centerIn: parent; name: confirm.info.glyph; size: 17; color: cc.onGlyph }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text {
                            text: Tr.t("%1 모드로 바꿀까요?").replace("%1", confirm.info.name)
                            font.family: Theme.font
                            font.pixelSize: 15
                            font.weight: Font.DemiBold
                            color: Theme.text1
                        }
                        Text {
                            text: Tr.t("바로 적용돼요 · 언제든 되돌릴 수 있어요")
                            font.family: Theme.font
                            font.pixelSize: 11
                            color: Theme.text2
                        }
                    }
                }
                Column {
                    width: parent.width
                    spacing: 7
                    Repeater {
                        model: confirm.shownMode !== "" ? PerfModes.lines(confirm.shownMode) : []
                        delegate: Item {
                            required property string modelData
                            width: cardCol.width
                            height: lineText.implicitHeight
                            Rectangle { x: 2; y: 7; width: 5; height: 5; radius: 2.5; color: Theme.accentText }
                            Text {
                                id: lineText
                                x: 15
                                width: parent.width - 15
                                text: modelData
                                wrapMode: Text.Wrap
                                font.family: Theme.font
                                font.pixelSize: 12
                                color: Theme.text1
                            }
                        }
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PillButton { text: Tr.t("취소"); onClicked: cc.pending = "" }
                    PillButton { text: Tr.t("전환"); accent: true; onClicked: cc.setMode(confirm.shownMode) }
                }
            }
        }
    }

    PowerMenu {
        id: powerMenu
        onActionTaken: cc.close()
        onAboutToShow: cc.autoClose = false
        onClosed: { cc.autoClose = true; giveBack(cc) }
    }
}
